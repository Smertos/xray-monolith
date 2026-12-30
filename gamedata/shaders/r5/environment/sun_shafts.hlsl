#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/shadow_filter.hlsl"
#include "common/tonemap.hlsl"

// R4 accum_volumetric_sun.ps and combine_volumetric.ps: adds the sun shafts to
// everything but the UI, and to the image that the exposure follows. The pass does not
// run without them.

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_exposure StructuredBuffer<R5ExposureState> exposure;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_sunShadowData StructuredBuffer<R5SunShadowData> sunShadowData;
XRAY_R5_BINDING_sunViews StructuredBuffer<R5SunViewState> sunViews;
XRAY_R5_BINDING_sunShadow2 Texture2D<float> sunShadow2;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];

struct R5FullscreenOutput
{
    float4 position : SV_Position;
};

R5FullscreenOutput vs_fullscreen(uint vertex : SV_VertexID)
{
    R5FullscreenOutput output;
    output.position = float4(vertex == 2 ? 3.0 : -1.0,
        vertex == 1 ? 3.0 : -1.0, 0.0, 1.0);
    return output;
}

// sample_hw_pcf in the far shadow map. Beyond its edge the last texel counts.
float r5_far_sun_visibility(R5SunShadowData shadow, float3 clip)
{
    float2 size;
    sunShadow2.GetDimensions(size.x, size.y);
    return r5_shadow_gather(sunShadow2, materialSamplers[XRAY_R5_SAMPLER_POINT_CLAMP],
        size, clip.xy * 0.5 + 0.5, saturate(clip.z + shadow.depthBias.z));
}

// How much of the sun the air on a view ray scatters.
float r5_sun_shafts(R5FrameData frame, float2 position, float2 ndc, float depth)
{
    // More toward the sun.
    float density = frame.sunShafts.x * (0.6 - 0.4 * dot(
        normalize(frame.sunDirection.xyz), normalize(frame.viewProjection[3].xyz)));
    R5SunShadowData shadow = sunShadowData[0];
    if (r5_is_sky(depth) || (shadow.settings.x & 4u) == 0u)
        return density;
    // See r5_sun_shadow.
    if (sunViews[0].seesSky == 0u)
        return 0.0;

    uint domain = depth < XRAY_R5_HUD_DEPTH_SCALE ?
        XRAY_R5_DRAW_DOMAIN_HUD : XRAY_R5_DRAW_DOMAIN_WORLD;
    float3 surface = r5_world_position(frame, domain, ndc, depth);
    float viewDepth = dot(frame.viewProjection[3], float4(surface, 1.0));
    float4 end = mul(shadow.viewProjection2, float4(surface, 1.0));
    float4 start = mul(shadow.viewProjection2, float4(frame.cameraPosition.xyz, 1.0));
    float count = frame.sunShafts.y;
    // R4 reads a random texture here, also between -1 and 1.
    float jitter = 2.0 * frac(52.9829189 *
        frac(dot(position, float2(0.06711056, 0.00583715)))) - 1.0;
    float stride = (count - jitter) / (count * count);
    float visible = 0.0;
    [loop]
    for (float index = 0.0; index < count; index += 1.0)
    {
        float part = 1.0 - index * stride;
        if (viewDepth * part > 0.3)
        {
            float4 clip = lerp(start, end, part);
            visible += r5_far_sun_visibility(shadow, clip.xyz / clip.w);
        }
    }
    return density * visible / count;
}

struct R5ShaftsOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
    XRAY_R5_COLOR_OUTPUT_brightColor float4 brightColor : SV_Target1;
};

R5ShaftsOutput ps_shafts(R5FullscreenOutput input)
{
    R5FrameData frame = frameData[0];
    float2 ndc = input.position.xy * frame.resolutionAndInvResolution.zw * 2.0 - 1.0;
    float amount = r5_sun_shafts(frame, input.position.xy, ndc,
        sceneDepth.Load(int3(input.position.xy, 0)));
    clip(amount - 0.00001);
    float3 light = amount * frame.sunColor.rgb;
    float scale = exposure[0].applied;
    R5ShaftsOutput output;
    output.sceneColor = float4(saturate(r5_tonemap(light, scale)), 0.0);
    output.brightColor = float4(saturate(light * scale / XRAY_R5_BRIGHT_RANGE), 0.0);
    return output;
}
