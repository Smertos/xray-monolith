#include "common/abi_types.hlsl"

// R4 depth_of_field.ps with the first two passes of phase_blur. None of the three
// passes runs while r2_dof_enable is off.

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_source Texture2D<float4> source;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
#ifdef XRAY_R5_BINDING_sceneDepth
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
#endif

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

// The blurred image has half the size of the frame. It uses this corner of its image.
R5FullscreenOutput vs_half(uint vertex : SV_VertexID)
{
    float2 half = ceil(frameData[0].resolutionAndInvResolution.xy * 0.5) *
        frameData[0].resolutionAndInvResolution.zw;
    // Two triangles: 0 1 2 and 1 2 3.
    uint index = vertex % 3u + vertex / 3u;
    float2 corner = float2(index & 1u, index >> 1u);
    R5FullscreenOutput output;
    output.position = float4(corner * half * 2.0 - 1.0, 0.0, 1.0);
    return output;
}

// pp_blur.ps: seven taps with a deviation of 2.5. R4 reads one pixel of the frame for
// each tap; the mean of four flickers less.
float3 r5_half_blur(float2 position, float2 direction, float2 last)
{
    float2 texel = frameData[0].resolutionAndInvResolution.zw;
    float3 color = 0.0;
    float total = 0.0;
    [unroll]
    for (int tap = -3; tap <= 3; ++tap)
    {
        float weight = exp(-0.08 * float(tap * tap));
        float2 place = clamp(position + float(tap) * direction, 0.5, last);
        color += weight * source.SampleLevel(
            materialSamplers[XRAY_R5_SAMPLER_CLAMP], place * texel, 0.0).rgb;
        total += weight;
    }
    return color / total;
}

#ifdef XRAY_R5_COLOR_OUTPUT_blur
struct R5BlurOutput
{
    XRAY_R5_COLOR_OUTPUT_blur float4 blur : SV_Target0;
};

R5BlurOutput ps_blur_x(R5FullscreenOutput input)
{
    R5BlurOutput output;
    output.blur = float4(r5_half_blur(input.position.xy * 2.0, float2(2.0, 0.0),
        frameData[0].resolutionAndInvResolution.xy - 0.5), 1.0);
    return output;
}

R5BlurOutput ps_blur_y(R5FullscreenOutput input)
{
    R5BlurOutput output;
    output.blur = float4(r5_half_blur(input.position.xy, float2(0.0, 1.0),
        ceil(frameData[0].resolutionAndInvResolution.xy * 0.5) - 0.5), 1.0);
    return output;
}
#endif

#ifdef XRAY_R5_BINDING_sceneDepth
struct R5DofOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
};

R5DofOutput ps_dof(R5FullscreenOutput input)
{
    R5FrameData frame = frameData[0];
    float depth = sceneDepth.Load(int3(input.position.xy, 0));
    // The game gives the sky a distance of its own.
    float viewDepth = frame.depthOfField.w;
    if (depth < 1.0)
    {
        uint domain = depth < XRAY_R5_HUD_DEPTH_SCALE ?
            XRAY_R5_DRAW_DOMAIN_HUD : XRAY_R5_DRAW_DOMAIN_WORLD;
        float2 ndc = input.position.xy * frame.resolutionAndInvResolution.zw * 2.0 - 1.0;
        viewDepth = dot(frame.viewProjection[3],
            float4(r5_world_position(frame, domain, ndc, depth), 1.0));
    }
    float distance = viewDepth - frame.depthOfField.x;
    float amount = saturate(distance * frame.depthOfField.y) +
        saturate(distance * frame.depthOfField.z);
    // R4 adds the blurred image twelve times with this weight.
    amount = 12.0 * amount * amount;
    amount /= 1.0 + amount;
    clip(amount - 1.0 / 512.0);
    float2 place = min(input.position.xy * 0.5,
        ceil(frame.resolutionAndInvResolution.xy * 0.5) - 0.5);
    R5DofOutput output;
    output.sceneColor = float4(source.SampleLevel(materialSamplers[XRAY_R5_SAMPLER_CLAMP],
        place * frame.resolutionAndInvResolution.zw, 0.0).rgb, amount);
    return output;
}
#endif
