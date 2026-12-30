// Decides which shadow maps of lamps this frame draws. R4 leaves out hidden lamps with
// its occlusion buffer (HOM) and a query for the volume of each lamp.
#include "common/abi_types.hlsl"
#include "lighting/light_tiles.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_lights StructuredBuffer<R5LightRecord> lights;
XRAY_R5_BINDING_localShadows StructuredBuffer<R5LocalShadowRecord> localShadows;
XRAY_R5_BINDING_shadowViews RWStructuredBuffer<R5ShadowViewState> shadowViews;
XRAY_R5_BINDING_shadowSearch RWStructuredBuffer<R5ShadowSearch> shadowSearch;

groupshared uint groupCount;

// Whether a shadow map waits for a pixel that needs it.
bool r5_begin_shadow_view(R5LocalShadowRecord view)
{
    if (view.axisAndTexel.w <= 0.0)
        return false;
    R5ShadowViewState state = shadowViews[view.stateIndex];
    // The last frame has drawn what it needed.
    bool waits = state.outdated != 0u && state.needed == 0u;
    state.outdated = waits || view.redraw != 0u ? 1u : 0u;
    state.needed = 0u;
    shadowViews[view.stateIndex] = state;
    return state.outdated != 0u;
}

// The lights with a shadow map come first, and a thread looks at one of them.
[numthreads(64, 1, 1)]
void cs_shadow_views_begin(uint index : SV_GroupIndex)
{
    if (index == 0u)
        groupCount = 0u;
    shadowSearch[0].found[index] = 0u;
    GroupMemoryBarrierWithGroupSync();
    uint mapCount = frameData[0].rendererSettings1.w;
    if (index < r5_light_count(frameData[0]))
    {
        R5LightRecord light = lights[index];
        if (light.projectionIndex < mapCount)
        {
            R5WaitingLight waiting;
            waiting.sphere = float4(light.positionAndRange.xyz, r5_light_reach(light));
            waiting.light = index;
            waiting.firstView = light.projectionIndex;
            waiting.spot = light.type == XRAY_R5_LIGHT_SPOT ? 1u : 0u;
            waiting.views = 0u;
            uint views = waiting.spot != 0u ? 1u : 6u;
            for (uint view = 0u; view < views; ++view)
            {
                if (r5_begin_shadow_view(localShadows[light.projectionIndex + view]))
                    waiting.views |= 1u << view;
            }
            if (waiting.views != 0u && any(light.colorAndSpecular.rgb > 0.0))
            {
                uint place;
                InterlockedAdd(groupCount, 1u, place);
                shadowSearch[0].lights[place] = waiting;
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (index == 0u)
        shadowSearch[0].count = groupCount;
}
