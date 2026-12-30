// Orders leaves for a shadow map of the sun, the nearest to the sun first, and the far
// leaves of the camera, the nearest to the camera first. They hide many of the others
// then, whose pixels would cost the most. The picture is the same.
#include "common/abi_types.hlsl"

XRAY_R5_BINDING_alphaDraws StructuredBuffer<R5DrawRecord> alphaDraws;
XRAY_R5_BINDING_alphaDepths StructuredBuffer<float> alphaDepths;
XRAY_R5_BINDING_alphaDrawCount StructuredBuffer<uint> alphaDrawCount;
XRAY_R5_BINDING_indirectDraws RWStructuredBuffer<R5IndexedIndirectDraw> indirectDraws;

// Each draw counts those before it, so the work grows with the square of their number.
// The busiest shadow maps have about 300, and a view over a forest about 900. More than
// this keep the order of the culling.
static const uint R5_ORDERED_LEAVES = 1024u;

XRAY_R5_PUSH_CONSTANT struct R5CullConstants
{
    uint drawCount;
    uint viewIndex;
} cullConstants;

[numthreads(64, 1, 1)]
void cs_order_leaves(uint3 dispatchThread : SV_DispatchThreadID)
{
    uint index = dispatchThread.x;
    uint count = min(alphaDrawCount[0], cullConstants.drawCount);
    if (index >= count)
        return;
    uint place = index;
    if (count <= R5_ORDERED_LEAVES)
    {
        float depth = alphaDepths[index];
        place = 0u;
        // Eight numbers at a time, because Intel Xe reads them in one step. Those behind the
        // last one belong to an older frame, or are 0.
        [loop]
        for (uint first = 0u; first < count; first += 8u)
        {
            [unroll]
            for (uint other = first; other != first + 8u; ++other)
            {
                float otherDepth = alphaDepths[other];
                place += other < count && (otherDepth < depth ||
                    (otherDepth == depth && other < index)) ? 1u : 0u;
            }
        }
    }
    indirectDraws[place] = r5_indexed_command(alphaDraws[index], index);
}
