#include "common/abi_types.hlsl"
#include "common/bloom.hlsl"
#include "common/sun_shafts.hlsl"
#include "common/tonemap.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_brightColor Texture2D<float4> brightColor;
XRAY_R5_BINDING_exposure StructuredBuffer<R5ExposureState> exposure;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_sunShadowData StructuredBuffer<R5SunShadowData> sunShadowData;
XRAY_R5_BINDING_sunViews StructuredBuffer<R5SunViewState> sunViews;
XRAY_R5_BINDING_sunShadow2 Texture2D<float> sunShadow2;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
// See deferred_light.hlsl.
namespace r5_compare
{
XRAY_R5_BINDING_materialSamplers SamplerComparisonState materialSamplers[16];
}
XRAY_R5_BINDING_tiles RWStructuredBuffer<R5LuminanceTile> tiles;
XRAY_R5_BINDING_bloom RWStructuredBuffer<R5BloomTexel> bloom;

// R4 bloom_build.ps reduces the bright image to 256x256 8-bit texels, and
// bloom_luminance_1-3.ps average the luminance of all of them. Each group
// averages 8x8 texels here; cs_exposure averages the 32x32 groups.
static const float LuminanceImageSize = 256.0;
static const uint TilesPerRow = 32u;

groupshared float groupLuminance[64];

// The sun shafts in the bright image. Blending them into it would touch each pixel of the
// screen, but only these texels read it.
float3 r5_bright_shafts(R5FrameData frame, float2 uv)
{
    R5ShaftRays rays = r5_shaft_rays(frame, sunShadowData[0], uv * 2.0 - 1.0);
    if (r5_no_shafts(rays, sunViews[0]))
        return 0.0;
    float2 pixel = floor(uv * frame.resolutionAndInvResolution.xy) + 0.5;
    float amount = r5_sun_shafts(rays, sunShadow2,
        r5_compare::materialSamplers[XRAY_R5_SAMPLER_SHADOW], frame.sunShafts.y, pixel,
        sceneDepth.Load(int3(pixel, 0)));
    // The image has 8 bits.
    return floor(saturate(amount * frame.sunColor.rgb * exposure[0].applied /
        XRAY_R5_BRIGHT_RANGE) * 255.0 + 0.5) / 255.0;
}

[numthreads(64, 1, 1)]
void cs_luminance(uint3 group : SV_GroupID, uint thread : SV_GroupIndex)
{
    R5FrameData frame = frameData[0];
    uint2 texel = uint2(group.x % TilesPerRow, group.x / TilesPerRow) * 8u +
        uint2(thread % 8u, thread / 8u);
    float2 uv = float2(texel) / LuminanceImageSize +
        0.5 * frame.resolutionAndInvResolution.zw;
    const float tap = 0.5 / LuminanceImageSize;
    SamplerState clampSampler = materialSamplers[XRAY_R5_SAMPLER_CLAMP];
    float3 shafts = 0.0;
    [branch]
    if (frame.sunShafts.x > 0.0)
        shafts = r5_bright_shafts(frame, uv + 0.5 * tap);
    // The 8 bits of the image clamp the light together with the shafts.
    float3 sum =
        saturate(brightColor.SampleLevel(clampSampler, uv, 0.0).rgb + shafts) +
        saturate(brightColor.SampleLevel(clampSampler, uv + float2(tap, 0.0), 0.0).rgb + shafts) +
        saturate(brightColor.SampleLevel(clampSampler, uv + float2(0.0, tap), 0.0).rgb + shafts) +
        saturate(brightColor.SampleLevel(clampSampler, uv + float2(tap, tap), 0.0).rgb + shafts);
    // R4 divides four samples by two, and its 8-bit target clamps and rounds.
    float3 bright = floor(saturate(sum * 0.5) * 255.0 + 0.5) / 255.0;
    if (frame.rendererSettings1.y != 0u)
        bloom[texel.y * XRAY_R5_BLOOM_SIZE + texel.x].color = r5_pack_bloom(
            float4(bright, dot(sum * 0.5, 1.0) - frame.filmGammaAndBloom.y));
    groupLuminance[thread] = dot(bright,
        float3(0.2125, 0.7154, 0.0721) * XRAY_R5_BRIGHT_RANGE);
    GroupMemoryBarrierWithGroupSync();
    if (thread != 0u)
        return;
    // Sixteen values at a time, because one thread waits for each read.
    float average = 0.0;
    [loop]
    for (uint first = 0u; first != 64u; first += 16u)
    {
        [unroll]
        for (uint index = 0u; index != 16u; ++index)
            average += groupLuminance[first + index];
    }
    // A frame without a world has nothing to adapt to.
    tiles[group.x].luminance =
        frame.rendererSettings0.w != 0u ? average / 64.0 : -1.0;
}
