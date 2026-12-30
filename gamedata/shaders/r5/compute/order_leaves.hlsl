// Orders leaves for a shadow map of the sun, the nearest to the sun first, and the far
// leaves of the camera, the nearest to the camera first. They hide many of the others
// then, whose pixels would cost the most. The picture is the same.
#include "common/abi_types.hlsl"

XRAY_R5_BINDING_alphaDraws StructuredBuffer<R5DrawRecord> alphaDraws;
XRAY_R5_BINDING_alphaDepths StructuredBuffer<float> alphaDepths;
XRAY_R5_BINDING_alphaDrawCount StructuredBuffer<uint> alphaDrawCount;
XRAY_R5_BINDING_indirectDraws RWStructuredBuffer<R5IndexedIndirectDraw> indirectDraws;

// The busiest shadow maps have about 300, and a view over a forest about 900. More than
// this keep the order of the culling.
static const uint R5_ORDERED_LEAVES = 1024u;
static const uint R5_ORDER_THREADS = 128u;

// One group sorts all draws. It puts them into as many ranges of depth as it has threads,
// and compares only the draws of the same range.
groupshared float groupDepths[R5_ORDERED_LEAVES];
groupshared uint groupItems[R5_ORDERED_LEAVES];
groupshared uint groupSizes[R5_ORDER_THREADS];
groupshared uint groupFilled[R5_ORDER_THREADS];
groupshared uint groupStarts[R5_ORDER_THREADS + 1u];
groupshared uint groupLowest;
groupshared uint groupHighest;

// Numbers in the order of the depths, which can be negative.
uint r5_depth_key(float depth)
{
    uint bits = asuint(depth);
    return bits ^ ((bits >> 31u) != 0u ? 0xffffffffu : 0x80000000u);
}

float r5_key_depth(uint key)
{
    return asfloat(key ^ ((key >> 31u) != 0u ? 0x80000000u : 0xffffffffu));
}

uint r5_depth_range(float depth, float lowest, float scale)
{
    return min(uint(max((depth - lowest) * scale, 0.0)), R5_ORDER_THREADS - 1u);
}

[numthreads(R5_ORDER_THREADS, 1, 1)]
void cs_order_leaves(uint member : SV_GroupIndex)
{
    uint count = min(alphaDrawCount[0], XRAY_R5_MAX_DRAWS);
    uint index;
    if (count > R5_ORDERED_LEAVES)
    {
        for (index = member; index < count; index += R5_ORDER_THREADS)
            indirectDraws[index] = r5_indexed_command(alphaDraws[index], index);
        return;
    }

    groupSizes[member] = 0u;
    groupFilled[member] = 0u;
    if (member == 0u)
    {
        groupLowest = 0xffffffffu;
        groupHighest = 0u;
    }
    GroupMemoryBarrierWithGroupSync();
    uint lowestKey = 0xffffffffu;
    uint highestKey = 0u;
    for (index = member; index < count; index += R5_ORDER_THREADS)
    {
        float depth = alphaDepths[index];
        groupDepths[index] = depth;
        lowestKey = min(lowestKey, r5_depth_key(depth));
        highestKey = max(highestKey, r5_depth_key(depth));
    }
    InterlockedMin(groupLowest, lowestKey);
    InterlockedMax(groupHighest, highestKey);
    GroupMemoryBarrierWithGroupSync();

    float lowest = r5_key_depth(groupLowest);
    float scale = float(R5_ORDER_THREADS) / max(r5_key_depth(groupHighest) - lowest, 1e-20);
    for (index = member; index < count; index += R5_ORDER_THREADS)
        InterlockedAdd(groupSizes[r5_depth_range(groupDepths[index], lowest, scale)], 1u);
    GroupMemoryBarrierWithGroupSync();

    uint start = 0u;
    for (uint before = 0u; before < member; ++before)
        start += groupSizes[before];
    groupStarts[member] = start;
    if (member == R5_ORDER_THREADS - 1u)
        groupStarts[R5_ORDER_THREADS] = count;
    GroupMemoryBarrierWithGroupSync();

    for (index = member; index < count; index += R5_ORDER_THREADS)
    {
        uint range = r5_depth_range(groupDepths[index], lowest, scale);
        uint filled;
        InterlockedAdd(groupFilled[range], 1u, filled);
        groupItems[groupStarts[range] + filled] = index;
    }
    GroupMemoryBarrierWithGroupSync();

    for (index = member; index < count; index += R5_ORDER_THREADS)
    {
        float depth = groupDepths[index];
        uint range = r5_depth_range(depth, lowest, scale);
        uint place = groupStarts[range];
        uint end = groupStarts[range + 1u];
        for (uint item = place; item < end; ++item)
        {
            uint other = groupItems[item];
            float otherDepth = groupDepths[other];
            place += otherDepth < depth || (otherDepth == depth && other < index) ? 1u : 0u;
        }
        indirectDraws[place] = r5_indexed_command(alphaDraws[index], index);
    }
}
