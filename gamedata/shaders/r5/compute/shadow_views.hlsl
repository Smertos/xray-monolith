// Decides which shadow maps of lamps this frame draws. R4 leaves out hidden lamps with
// its occlusion buffer (HOM) and a query for the volume of each lamp.
#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_localShadows StructuredBuffer<R5LocalShadowRecord> localShadows;
XRAY_R5_BINDING_shadowViews RWStructuredBuffer<R5ShadowViewState> shadowViews;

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
    // The last frame has drawn what it needed.
    bool waits = state.outdated != 0u && state.needed == 0u;
    state.outdated = (waits ? state.outdated : 0u) | view.redraw;
    state.needed = 0u;
    shadowViews[view.stateIndex] = state;
}
