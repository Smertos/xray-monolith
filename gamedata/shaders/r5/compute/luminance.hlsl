#include "common/abi_types.hlsl"
#include "common/bloom.hlsl"
#include "common/tonemap.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_brightColor Texture2D<float4> brightColor;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
XRAY_R5_BINDING_tiles RWStructuredBuffer<R5LuminanceTile> tiles;
XRAY_R5_BINDING_bloom RWStructuredBuffer<R5BloomTexel> bloom;

// R4 bloom_build.ps reduces the bright image to 256x256 8-bit texels, and
// bloom_luminance_1-3.ps average the luminance of all of them. Each group
// averages 8x8 texels here; cs_exposure averages the 32x32 groups.
static const float LuminanceImageSize = 256.0;
static const uint TilesPerRow = 32u;

groupshared float groupLuminance[64];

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
    float3 sum =
        brightColor.SampleLevel(clampSampler, uv, 0.0).rgb +
        brightColor.SampleLevel(clampSampler, uv + float2(tap, 0.0), 0.0).rgb +
        brightColor.SampleLevel(clampSampler, uv + float2(0.0, tap), 0.0).rgb +
        brightColor.SampleLevel(clampSampler, uv + float2(tap, tap), 0.0).rgb;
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
    float average = 0.0;
    for (uint index = 0u; index != 64u; ++index)
        average += groupLuminance[index];
    // A frame without a world has nothing to adapt to.
    tiles[group.x].luminance =
        frame.rendererSettings0.w != 0u ? average / 64.0 : -1.0;
}
