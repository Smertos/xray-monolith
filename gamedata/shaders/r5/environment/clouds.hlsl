#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/forward_blend.hlsl"
#include "common/tonemap.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_exposure StructuredBuffer<R5ExposureState> exposure;
XRAY_R5_BINDING_litScene Texture2D<float4> litScene;
XRAY_R5_BINDING_skyScene Texture2D<float4> skyScene;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_cloud0 Texture2D<float4> cloud0;
XRAY_R5_BINDING_cloud1 Texture2D<float4> cloud1;
XRAY_R5_BINDING_sunDisc Texture2D<float4> sunDisc;
XRAY_R5_BINDING_sunShadowData StructuredBuffer<R5SunShadowData> sunShadowData;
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

struct R5CloudOutput
{
    // a: the sun shafts, which sun_shafts.hlsl adds after the forward surfaces.
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
    // R4's rt_Generic_1. Only cs_luminance reads it so far.
    XRAY_R5_COLOR_OUTPUT_brightColor float4 brightColor : SV_Target1;
};

// effects_sun.ps. R4 blends the sun between the sky and the clouds, and keeps it
// out of the bright image.
float3 r5_sun_disc(R5FrameData frame, float2 ndc)
{
    float2 offset = (ndc - frame.sunDisc.xy) / frame.sunDisc.zw;
    float2 uv = float2(0.5 - 0.5 * offset.x, 0.5 + 0.5 * offset.y);
    // The gradients stay valid, because every pixel of a quad computes the same.
    float2 gradient = 0.5 * abs(2.0 * frame.resolutionAndInvResolution.zw /
        frame.sunDisc.zw);
    if (any(abs(offset) > 1.0))
        return 0.0;
    float4 source = saturate(sunDisc.SampleGrad(materialSamplers[0], uv,
        float2(gradient.x, 0.0), float2(0.0, gradient.y)) * frame.sunDiscColor);
    return source.rgb * source.a;
}

// sample_hw_pcf: the far shadow map, filtered between four texels. Beyond its
// edge the last texel counts. A gather reads the same texels with any filter,
// but a device need not be able to filter this format.
float r5_far_sun_visibility(R5SunShadowData shadow, float3 clip)
{
    float2 size;
    sunShadow2.GetDimensions(size.x, size.y);
    float2 uv = clip.xy * 0.5 + 0.5;
    float4 lit = step(saturate(clip.z + shadow.depthBias.z), sunShadow2.GatherRed(
        materialSamplers[XRAY_R5_SAMPLER_POINT_CLAMP], uv));
    float2 share = frac(uv * size - 0.5);
    return lerp(lerp(lit.w, lit.z, share.x), lerp(lit.x, lit.y, share.x), share.y);
}

// accum_volumetric_sun.ps: how much of the sun the air on a view ray scatters.
float r5_sun_shafts(R5FrameData frame, float2 position, float2 ndc, float depth)
{
    float density = frame.sunShafts.x;
    [branch]
    if (density <= 0.0)
        return 0.0;
    // More toward the sun.
    density *= 0.6 - 0.4 * dot(normalize(frame.sunDirection.xyz),
        normalize(frame.viewProjection[3].xyz));
    R5SunShadowData shadow = sunShadowData[0];
    if (r5_is_sky(depth) || (shadow.settings.x & 4u) == 0u)
        return density;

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

R5CloudOutput ps_clouds(R5FullscreenOutput input)
{
    int2 pixel = int2(input.position.xy);
    float4 color = skyScene.Load(int3(pixel, 0));
    // sky2.ps divides the tone-mapped sky; clouds do not reach this image.
    float3 bright = saturate(color.rgb / XRAY_R5_BRIGHT_RANGE);
    color.rgb = saturate(color.rgb);
    R5FrameData frame = frameData[0];
    float scale = exposure[0].applied;
    float2 uv = input.position.xy * frame.resolutionAndInvResolution.zw;
    float2 ndc = uv * 2.0 - 1.0;
    float depth = sceneDepth.Load(int3(pixel, 0));
    bool isSky = r5_is_sky(depth);
    if (isSky && frame.sunDiscColor.a > 0.0)
        color.rgb = saturate(color.rgb + r5_sun_disc(frame, ndc));
    float fog = isSky ? 1.0 : r5_fog_factor(frame, ndc, depth);
    if (frame.cloudsColor.a > 0.0001 && fog > 0.0)
    {
        float3 direction = normalize(
            r5_unproject(frame.inverseViewProjection, ndc, 1.0) -
            frame.cameraPosition.xyz);
        float angle = -frame.skyRotationAndPadding.x;
        float sine;
        float cosine;
        sincos(angle, sine, cosine);
        direction = float3(cosine * direction.x + sine * direction.z,
            direction.y, -sine * direction.x + cosine * direction.z);

        // R4 renders a unit hemisphere scaled by (10, 0.4, 10).
        // Intersecting a centered view ray with that ellipsoid produces the
        // same local position without carrying a dedicated cloud mesh.
        float3 localPosition = normalize(direction / float3(10.0, 0.4, 10.0));
        if (localPosition.y > 0.0)
        {
            // The wind directions reach R4's clouds.vs in an unswizzled
            // D3DCOLOR, which exchanges the x of one with the y of the other.
            const float2 direction0 = float2(0.38268343, 0.70710678);
            const float2 direction1 = float2(-0.92387953, -0.70710678);
            float time = frame.timeAndFrame.x;
            float2 tc0 = localPosition.xz * 0.7 + direction0 * time * 0.01;
            float2 tc1 = localPosition.xz * 2.8 + direction1 * time * 0.005;
            // Clouds are not tone mapped; their light only takes the scale.
            float4 clouds = frame.cloudsColor *
                (cloud0.Sample(materialSamplers[0], tc0) +
                    cloud1.Sample(materialSamplers[0], tc1));
            clouds.a *= pow(saturate(localPosition.y), 25.0);
            color.rgb = lerp(color.rgb,
                saturate(clouds.rgb * scale), saturate(clouds.a));
        }
    }

    // R4 draws sky and clouds first, then blends combine_1 over them with the
    // squared fog factor, so distant geometry dissolves into the actual sky.
    // Fog is mixed before tone mapping, the sky after it.
    if (!isSky)
    {
        float3 fogged = lerp(litScene.Load(int3(pixel, 0)).rgb,
            frame.fogColor.rgb, fog);
        color.rgb = lerp(saturate(r5_tonemap(fogged, scale)), color.rgb, fog * fog);
        bright = lerp(saturate(max(fogged, 0.0) * scale / XRAY_R5_BRIGHT_RANGE),
            bright, fog * fog);
    }

    float shafts = r5_sun_shafts(frame, input.position.xy, ndc, depth);
    bright = saturate(bright + saturate(shafts * frame.sunColor.rgb * scale /
        XRAY_R5_BRIGHT_RANGE));

    R5CloudOutput output;
    output.sceneColor = float4(color.rgb, shafts);
    output.brightColor = float4(bright, 1.0);
    return output;
}
