// The farthest depth in each cell of the picture when all solid things are drawn. A leaf
// that is farther than that everywhere cannot be seen; see r5_box_unseen.
#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
XRAY_R5_BINDING_farthestDepths RWStructuredBuffer<float> farthestDepths;
#include "compute/screen_cells.hlsl"

// Depths are positive, so their bits have the same order.
groupshared uint groupFarthest;

[numthreads(64, 1, 1)]
void cs_farthest_depths(uint3 dispatchThread : SV_DispatchThreadID, uint member : SV_GroupIndex)
{
    if (member == 0u)
        groupFarthest = 0u;
    GroupMemoryBarrierWithGroupSync();
    R5Cell cell = r5_cell(dispatchThread.x);
    float4 depths = 0.0;
    uint2 corner;
    // Four reads at a time wait for the texture unit only once.
    for (corner.y = cell.first.y; corner.y < cell.last.y; corner.y += 4u)
    {
        for (corner.x = cell.first.x; corner.x < cell.last.x; corner.x += 4u)
        {
            R5CellGathers gathers = r5_cell_gathers(cell, corner);
            [unroll]
            for (uint index = 0u; index < 4u; ++index)
                depths = max(depths, r5_gather_depths(gathers.uv[index]));
        }
    }
    float farthest = -r5_smallest(-depths);
    uint2 place = r5_cell_place(dispatchThread.x);
    farthestDepths[place.y * R5_CELLS.x + place.x] = farthest;
    uint ofWave = asuint(WaveActiveMax(farthest));
    if (WaveIsFirstLane())
        InterlockedMax(groupFarthest, ofWave);
    GroupMemoryBarrierWithGroupSync();
    if (member == 0u)
        farthestDepths[R5_CELLS.x * R5_CELLS.y + dispatchThread.x / 64u] = asfloat(groupFarthest);
}
