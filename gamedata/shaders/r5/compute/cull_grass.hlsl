// Leaves out the blades of grass that no pixel can show.
#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_grassRuns StructuredBuffer<R5GrassRun> grassRuns;
XRAY_R5_BINDING_sourceBlades StructuredBuffer<R5GrassBlade> sourceBlades;
XRAY_R5_BINDING_farthestDepths StructuredBuffer<float> farthestDepths;
XRAY_R5_BINDING_blades RWStructuredBuffer<R5GrassBlade> blades;
XRAY_R5_BINDING_indirectDraws RWStructuredBuffer<R5IndexedIndirectDraw> indirectDraws;
XRAY_R5_BINDING_drawCount RWStructuredBuffer<uint> drawCount;
#include "compute/screen_cells.hlsl"
#include "compute/box_unseen.hlsl"

// Wherever the wind of this frame can move the blade; see vs_grass.
R5DrawBox r5_blade_box(R5GrassRun run, R5GrassBlade blade)
{
    float3 axisX, axisY;
    r5_grass_axes(blade, axisX, axisY);
    float3 axisZ = cross(axisX, axisY);
    float3 center = (run.low + run.high) * 0.5;
    float3 extent = (run.high - run.low) * 0.5;
    float3 place = blade.scale * (center.x * axisX + center.y * axisY + center.z * axisZ);
    float3 size = blade.scale *
        (extent.x * abs(axisX) + extent.y * abs(axisY) + extent.z * abs(axisZ));
    // No vertex is stiffer than 1.
    size.xz += abs(float2(run.windX, run.windZ)) * (abs(place.y) + size.y);
    R5DrawBox box;
    box.center = float4(blade.position + place, 0.0);
    // The box of a model can be unknown.
    box.extent = float4(any(run.high < run.low) ? -1.0 : size, 0.0);
    return box;
}

groupshared uint seen[4];

// A group for each run. The blades that stay keep their order, near to far, and so do the
// runs, because each has a draw of its own.
[numthreads(XRAY_R5_GRASS_RUN_BLADES, 1, 1)]
void cs_cull_grass(uint3 group : SV_GroupID, uint member : SV_GroupIndex)
{
    if (member < 4u)
        seen[member] = 0u;
    GroupMemoryBarrierWithGroupSync();
    R5GrassRun run = grassRuns[group.x];
    R5GrassBlade blade = (R5GrassBlade)0;
    bool visible = false;
    [branch]
    if (member < run.bladeCount)
    {
        blade = sourceBlades[run.firstBlade + member];
        visible = !r5_box_unseen(r5_blade_box(run, blade));
    }
    uint word = member / 32u;
    uint bit = 1u << (member % 32u);
    if (visible)
        InterlockedOr(seen[word], bit);
    GroupMemoryBarrierWithGroupSync();
    uint4 counts = countbits(uint4(seen[0], seen[1], seen[2], seen[3]));
    if (visible)
    {
        uint before = countbits(seen[word] & (bit - 1u));
        [unroll]
        for (uint other = 0u; other < 3u; ++other)
            before += other < word ? counts[other] : 0u;
        blades[run.firstBlade + before] = blade;
    }
    if (member != 0u)
        return;
    R5IndexedIndirectDraw command;
    command.indexCount = run.indexCount;
    command.instanceCount = counts.x + counts.y + counts.z + counts.w;
    command.firstIndex = run.firstIndex;
    command.vertexOffset = 0;
    // SV_InstanceID is the index of the blade.
    command.firstInstance = run.firstBlade;
    indirectDraws[group.x] = command;
    if (command.instanceCount != 0u)
        InterlockedMax(drawCount[0], group.x + 1u);
}
