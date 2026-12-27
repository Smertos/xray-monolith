#include "common/abi_types.hlsl"
#include "common/bloom.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_bloom StructuredBuffer<R5BloomTexel> bloom;
XRAY_R5_BINDING_filtered RWStructuredBuffer<R5BloomTexel> filtered;

// R4 bloom_filter.ps. Its taps lie only on one side of the texel: at -1.5, -3.5,
// and so on to -13.5. Each reads the average of two texels.
void r5_filter_bloom(uint index, bool vertical)
{
    R5FrameData frame = frameData[0];
    if (frame.rendererSettings1.y == 0u)
        return;
    int2 texel = int2(index % XRAY_R5_BLOOM_SIZE, index / XRAY_R5_BLOOM_SIZE);
    int2 axis = vertical ? int2(0, 1) : int2(1, 0);
    uint set = vertical ? 2u : 0u;
    float4 sum = 0.0;
    [unroll]
    for (int tap = 0; tap != 8; ++tap)
    {
        int2 near = max(texel - axis * max(2 * tap - 1, 0), 0);
        int2 far = max(texel - axis * 2 * tap, 0);
        sum += frame.bloomWeights[set + uint(tap) / 4u][uint(tap) % 4u] * 0.5 *
            (r5_unpack_bloom(bloom[near.y * XRAY_R5_BLOOM_SIZE + near.x].color) +
                r5_unpack_bloom(bloom[far.y * XRAY_R5_BLOOM_SIZE + far.x].color));
    }
    filtered[index].color = r5_pack_bloom(sum);
}

[numthreads(64, 1, 1)]
void cs_bloom_x(uint3 thread : SV_DispatchThreadID)
{
    r5_filter_bloom(thread.x, false);
}

[numthreads(64, 1, 1)]
void cs_bloom_y(uint3 thread : SV_DispatchThreadID)
{
    r5_filter_bloom(thread.x, true);
}
