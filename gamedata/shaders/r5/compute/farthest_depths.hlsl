// The farthest depth in each cell of the picture when all solid things are drawn. A leaf
// that is farther than that everywhere cannot be seen; see r5_hidden_by_solids.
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
    float farthest = 0.0;
    float2 texel = frameData[0].resolutionAndInvResolution.zw;
    for (uint y = cell.first.y; y < cell.last.y; y += 2u)
    {
        for (uint x = cell.first.x; x < cell.last.x; x += 2u)
        {
            float4 depths = sceneDepth.GatherRed(
                materialSamplers[XRAY_R5_SAMPLER_POINT_CLAMP], (float2(x, y) + 1.0) * texel);
            farthest = max(farthest, max(max(depths.x, depths.y), max(depths.z, depths.w)));
        }
    }
    uint2 place = r5_cell_place(dispatchThread.x);
    farthestDepths[place.y * R5_CELLS.x + place.x] = farthest;
    InterlockedMax(groupFarthest, asuint(farthest));
    GroupMemoryBarrierWithGroupSync();
    if (member == 0u)
        farthestDepths[R5_CELLS.x * R5_CELLS.y + dispatchThread.x / 64u] = asfloat(groupFarthest);
}
