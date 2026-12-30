// Decides which shadow maps of lamps this frame draws. R4 leaves out hidden lamps with
// its occlusion buffer (HOM) and a query for the volume of each lamp.
#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_localShadows StructuredBuffer<R5LocalShadowRecord> localShadows;
XRAY_R5_BINDING_shadowViews RWStructuredBuffer<R5ShadowViewState> shadowViews;
XRAY_R5_BINDING_shadowParts RWStructuredBuffer<R5ShadowPart> shadowParts;

[numthreads(64, 1, 1)]
void cs_shadow_views_begin(uint3 dispatchThread : SV_DispatchThreadID)
{
    // Two steps, because || of HLSL 2016 also reads a record that does not exist.
    if (dispatchThread.x >= frameData[0].rendererSettings1.w)
        return;
    R5LocalShadowRecord view = localShadows[dispatchThread.x];
    if (view.axisAndTexel.w <= 0.0)
        return;
    R5ShadowViewState state = shadowViews[view.stateIndex];
    // The last frame has drawn what it needed. A map that it drew only in part is not
    // complete, so it is drawn once more when nothing moves in it any longer.
    bool waits = state.outdated != 0u && state.needed == 0u;
    bool incomplete = (state.outdated & XRAY_R5_SHADOW_IN_PART) != 0u;
    state.outdated = view.redraw != 0u ? view.redraw :
        waits || incomplete ? XRAY_R5_SHADOW_DRAW : 0u;
    state.needed = 0u;
    shadowViews[view.stateIndex] = state;
    R5ShadowPart part;
    part.edges = 0x7fffffff;
    part.farthest = 0x7fffffff;
    part.pad0 = 0;
    shadowParts[view.stateIndex] = part;
}
