// Decides which shadow maps of lamps this frame draws. R4 leaves out hidden lamps with
// its occlusion buffer (HOM) and a query for the volume of each lamp.
#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/surface.hlsl"
#include "lighting/light_tiles.hlsl"
#include "lighting/shadow_view.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_localShadows StructuredBuffer<R5LocalShadowRecord> localShadows;
XRAY_R5_BINDING_shadowViews RWStructuredBuffer<R5ShadowViewState> shadowViews;

#ifndef XRAY_R5_BINDING_lights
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
    state.outdated = waits || view.redraw != 0u ? 1u : 0u;
    state.needed = 0u;
    shadowViews[view.stateIndex] = state;
}
#else
XRAY_R5_BINDING_lights StructuredBuffer<R5LightRecord> lights;
XRAY_R5_BINDING_lightTiles StructuredBuffer<R5LightTile> lightTiles;
XRAY_R5_BINDING_gbufferAlbedo Texture2D<float4> gbufferAlbedo;
XRAY_R5_BINDING_gbufferNormalGloss Texture2D<float4> gbufferNormalGloss;
XRAY_R5_BINDING_gbufferMaterial Texture2D<float4> gbufferMaterial;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;

bool r5_view_waits(uint view)
{
    R5LocalShadowRecord shadow = localShadows[view];
    if (shadow.axisAndTexel.w <= 0.0)
        return false;
    R5ShadowViewState state = shadowViews[shadow.stateIndex];
    return state.outdated != 0u && state.needed == 0u;
}

// Marks the views that light a pixel of the tile. Lights with a shadow map come first,
// and at most 64 of them exist.
[numthreads(64, 1, 1)]
void cs_shadow_views_find(uint3 dispatchThread : SV_DispatchThreadID)
{
    R5FrameData frame = frameData[0];
    uint lightCount = min(r5_light_count(frame), 64u);
    if (lightCount == 0u || frame.rendererSettings1.w == 0u)
        return;
    // A group covers 8x8 tiles, as in cs_light_tiles.
    uint group = dispatchThread.x / 64u;
    uint member = dispatchThread.x % 64u;
    uint2 groups = R5_LIGHT_TILES / 8u;
    uint2 tile = uint2(group % groups.x, group / groups.x) * 8u +
        uint2(member % 8u, member / 8u);

    uint2 candidates = ~0u;
    if (r5_has_light_tiles(r5_light_count(frame)))
    {
        R5LightTile reached = lightTiles[r5_light_tile_index(tile)];
        candidates = uint2(reached.lights[0], reached.lights[1]);
    }
    uint2 waiting = 0u;
    uint lightIndex;
    for (lightIndex = 0u; lightIndex < lightCount; ++lightIndex)
    {
        if ((candidates[lightIndex / 32u] & (1u << (lightIndex % 32u))) == 0u)
            continue;
        R5LightRecord light = lights[lightIndex];
        if (light.projectionIndex >= frame.rendererSettings1.w ||
            !any(light.colorAndSpecular.rgb > 0.0))
            continue;
        uint views = light.type == XRAY_R5_LIGHT_SPOT ? 1u : 6u;
        for (uint view = 0u; view < views; ++view)
        {
            if (!r5_view_waits(light.projectionIndex + view))
                continue;
            waiting[lightIndex / 32u] |= 1u << (lightIndex % 32u);
            break;
        }
    }
    if (all(waiting == 0u))
        return;

    uint2 size = r5_light_tile_size(frame);
    uint2 first = tile * size;
    uint2 last = min(first + size, uint2(frame.resolutionAndInvResolution.xy));
    // The views of each light that the tile has marked already.
    uint marked[64];
    for (lightIndex = 0u; lightIndex < 64u; ++lightIndex)
        marked[lightIndex] = 0u;
    for (uint y = first.y; y < last.y; ++y)
    {
        for (uint x = first.x; x < last.x; ++x)
        {
            int3 pixel = int3(x, y, 0);
            float depth = sceneDepth.Load(pixel);
            if (r5_is_sky(depth))
                continue;
            float2 uv = (float2(x, y) + 0.5) * frame.resolutionAndInvResolution.zw;
            float3 position = r5_world_position(frame,
                r5_decode_draw_domain(gbufferAlbedo.Load(pixel).a), uv * 2.0 - 1.0, depth);
            for (lightIndex = 0u; lightIndex < lightCount; ++lightIndex)
            {
                if ((waiting[lightIndex / 32u] & (1u << (lightIndex % 32u))) == 0u)
                    continue;
                R5LightRecord light = lights[lightIndex];
                float3 toLight = light.positionAndRange.xyz - position;
                float reach = r5_light_reach(light);
                if (dot(toLight, toLight) >= reach * reach ||
                    !r5_shadow_view_matters(
                        r5_decode_normal_octahedron(gbufferNormalGloss.Load(pixel).xy),
                        r5_decode_normal_octahedron(gbufferMaterial.Load(pixel).zw), toLight))
                    continue;
                bool spot = light.type == XRAY_R5_LIGHT_SPOT;
                if (spot)
                {
                    R5LocalShadowRecord projection = localShadows[light.projectionIndex];
                    if (!r5_in_spot(light, projection, position, normalize(toLight)))
                        continue;
                }
                uint views = spot ? 1u : r5_point_shadow_faces(toLight);
                views &= ~marked[lightIndex];
                marked[lightIndex] |= views;
                if (marked[lightIndex] == (spot ? 1u : 63u))
                    waiting[lightIndex / 32u] &= ~(1u << (lightIndex % 32u));
                [loop]
                while (views != 0u)
                {
                    R5LocalShadowRecord shadow =
                        localShadows[light.projectionIndex + firstbitlow(views)];
                    views &= views - 1u;
                    if (shadow.axisAndTexel.w > 0.0)
                        shadowViews[shadow.stateIndex].needed = 1u;
                }
            }
        }
    }
}
#endif
