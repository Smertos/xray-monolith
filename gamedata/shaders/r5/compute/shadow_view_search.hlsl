// Finds the outdated shadow maps of lamps that light a pixel of the frame. Most of them
// light many pixels, so a first pass tests one pixel of each cell of the screen. The
// second pass tests all pixels, but only where a view that is still missing can be.
#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/surface.hlsl"
#include "common/view_ray.hlsl"
#include "lighting/light_tiles.hlsl"
#include "lighting/shadow_view.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_lights StructuredBuffer<R5LightRecord> lights;
XRAY_R5_BINDING_localShadows StructuredBuffer<R5LocalShadowRecord> localShadows;
XRAY_R5_BINDING_shadowViews RWStructuredBuffer<R5ShadowViewState> shadowViews;
XRAY_R5_BINDING_shadowSearch RWStructuredBuffer<R5ShadowSearch> shadowSearch;
XRAY_R5_BINDING_gbufferNormal Texture2D<float2> gbufferNormal;
XRAY_R5_BINDING_gbufferMaterial Texture2D<float4> gbufferMaterial;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
#ifdef XRAY_R5_BINDING_cellDepths
XRAY_R5_BINDING_cellDepths StructuredBuffer<R5CellDepths> cellDepths;
#endif
#include "compute/screen_cells.hlsl"

// The position that the lamps light, or false for the sky.
bool r5_lit_pixel(int3 pixel, out float3 position)
{
    position = 0.0;
    float depth = sceneDepth.Load(pixel);
    if (r5_is_sky(depth))
        return false;
    float2 ndc = (float2(pixel.xy) + 0.5) *
        frameData[0].resolutionAndInvResolution.zw * 2.0 - 1.0;
    position = r5_lit_position(frameData[0], r5_depth_domain(depth), ndc, depth);
    return true;
}

// The waiting views of a light that light a pixel.
uint r5_lit_views(R5WaitingLight waiting, int3 pixel, float3 position)
{
    uint views = waiting.views;
    float3 toLight = waiting.sphere.xyz - position;
    if (dot(toLight, toLight) >= waiting.sphere.w * waiting.sphere.w)
        return 0u;
    if (waiting.spot != 0u)
    {
        if (!r5_in_spot(lights[waiting.light], localShadows[waiting.firstView], position,
                normalize(toLight)))
            return 0u;
    }
    else
        views &= r5_point_shadow_faces(toLight);
    if (views == 0u || !r5_shadow_view_matters(
            r5_decode_normal_octahedron(gbufferNormal.Load(pixel).xy),
            r5_receiver_normal(r5_material_bits(gbufferMaterial.Load(pixel))), toLight))
        return 0u;
    return views;
}

// Only what nobody has marked. Many threads that write to the same place wait for each
// other on Intel Xe.
void r5_mark_views(uint slot, uint firstView, uint views)
{
    if (views == 0u)
        return;
    views &= ~shadowSearch[0].found[slot];
    if (views == 0u)
        return;
    uint before;
    InterlockedOr(shadowSearch[0].found[slot], views, before);
    views &= ~before;
    while (views != 0u)
    {
        uint view = firstView + firstbitlow(views);
        views &= views - 1u;
        shadowViews[localShadows[view].stateIndex].needed = 1u;
    }
}

#ifndef XRAY_R5_BINDING_cellDepths
[numthreads(64, 1, 1)]
void cs_shadow_views_sample(uint3 dispatchThread : SV_DispatchThreadID)
{
    uint count = shadowSearch[0].count;
    if (count == 0u)
        return;
    R5Cell cell = r5_cell(dispatchThread.x);
    int3 pixel = int3((cell.first + cell.last) / 2u, 0);
    float3 position = 0.0;
    // The last cells can lie beyond the picture.
    bool lit = all(cell.first < cell.last) && r5_lit_pixel(pixel, position);
    for (uint slot = 0u; slot < count; ++slot)
    {
        R5WaitingLight waiting = shadowSearch[0].lights[slot];
        // One thread marks for the wave. A driver that merges threads of different lights
        // here loses only views that the second pass finds.
        uint views = WaveActiveBitOr(lit ? r5_lit_views(waiting, pixel, position) : 0u);
        if (WaveIsFirstLane())
            r5_mark_views(slot, waiting.firstView, views);
    }
}
#else
// The waiting views that a box can touch. Its corners are relative to the light.
uint r5_views_at_box(R5WaitingLight waiting, float3 low, float3 high)
{
    // From the light to the box, along each axis.
    float3 gap = max(max(low, -high), 0.0);
    if (dot(gap, gap) >= waiting.sphere.w * waiting.sphere.w)
        return 0u;
    if (waiting.spot == 0u)
    {
        // A view sees what is at least as far along its axis as beside it.
        float3 beside = max(gap.yxx, gap.zzy);
        bool3 ahead = high >= beside;
        bool3 behind = -low >= beside;
        return waiting.views & (uint(ahead.x) | uint(behind.x) << 1u | uint(ahead.y) << 2u |
            uint(behind.y) << 3u | uint(ahead.z) << 4u | uint(behind.z) << 5u);
    }
    float4x4 view = localShadows[waiting.firstView].viewProjection;
    float3 middle = (low + high) * 0.5 + waiting.sphere.xyz;
    float3 extent = (high - low) * 0.5;
    float4 sides[4] = {view[3] + view[0], view[3] - view[0], view[3] + view[1], view[3] - view[1]};
    [unroll]
    for (uint side = 0u; side < 4u; ++side)
    {
        if (dot(sides[side], float4(middle, 1.0)) + dot(abs(sides[side].xyz), extent) < 0.0)
            return 0u;
    }
    return waiting.views;
}

uint2 r5_light_bit(uint index)
{
    uint bit = 1u << (index & 31u);
    return index < 32u ? uint2(bit, 0u) : uint2(0u, bit);
}

[numthreads(64, 1, 1)]
void cs_shadow_views_find(uint3 dispatchThread : SV_DispatchThreadID)
{
    uint count = shadowSearch[0].count;
    if (count == 0u)
        return;
    R5Cell cell = r5_cell(dispatchThread.x);
    // The last cells can lie beyond the picture.
    if (any(cell.first >= cell.last))
        return;
    // Nothing is read for a cell whose line of sight misses all the lights.
    R5TilePlanes planes = r5_tile_planes(frameData[0], float2(cell.first), float2(cell.last));
    uint2 near = 0u;
    uint slot;
    for (slot = 0u; slot < count; ++slot)
    {
        R5WaitingLight waiting = shadowSearch[0].lights[slot];
        float4 center = float4(waiting.sphere.xyz, 1.0);
        float4 outside = float4(dot(planes.sides[0], center), dot(planes.sides[1], center),
            dot(planes.sides[2], center), dot(planes.sides[3], center));
        if ((waiting.views & ~shadowSearch[0].found[slot]) != 0u &&
            all(outside <= waiting.sphere.w * 1.001 + 0.02))
            near |= r5_light_bit(slot);
    }
    if (all(near == 0u))
        return;
    R5CellDepths depths = cellDepths[r5_cell_index(r5_cell_place(dispatchThread.x))];
    if (depths.nearest >= 1.0)
        return;

    // The box around the part of the view between these depths.
    R5ViewRays rays = r5_view_rays(frameData[0]);
    float2 texel = frameData[0].resolutionAndInvResolution.zw;
    float2 middle = float2(cell.first + cell.last) * texel - 1.0;
    float2 size = float2(cell.last - cell.first) * texel;
    float3 center = rays.forward + middle.x * rays.right + middle.y * rays.up;
    float3 extent = size.x * abs(rays.right) + size.y * abs(rays.up);
    float nearest = r5_world_view_depth(frameData[0], depths.nearest);
    float farthest = r5_world_view_depth(frameData[0], depths.farthest);
    float3 low = min((center - extent) * nearest, (center - extent) * farthest);
    float3 high = max((center + extent) * nearest, (center + extent) * farthest);
    // The pixels compute their positions with other rounding errors.
    float3 margin = 0.02 + 0.002 * max(abs(low), abs(high));
    low += frameData[0].cameraPosition.xyz - margin;
    high += frameData[0].cameraPosition.xyz + margin;

    uint2 reached = 0u;
    for (slot = 0u; slot < count; ++slot)
    {
        R5WaitingLight waiting = shadowSearch[0].lights[slot];
        if (any((near & r5_light_bit(slot)) != 0u) &&
            r5_views_at_box(waiting, low - waiting.sphere.xyz, high - waiting.sphere.xyz) != 0u)
            reached |= r5_light_bit(slot);
    }
    if (all(reached == 0u))
        return;

    // All lights at one pixel after the other, so that a position is made only once.
    for (uint y = cell.first.y; y < cell.last.y; ++y)
    {
        // Others may have found the rest of a light meanwhile.
        for (slot = 0u; slot < count; ++slot)
        {
            if ((shadowSearch[0].lights[slot].views & ~shadowSearch[0].found[slot]) == 0u)
                reached &= ~r5_light_bit(slot);
        }
        if (all(reached == 0u))
            return;
        for (uint x = cell.first.x; x < cell.last.x; ++x)
        {
            int3 pixel = int3(x, y, 0);
            float3 position;
            if (!r5_lit_pixel(pixel, position))
                continue;
            for (slot = 0u; slot < count; ++slot)
            {
                if (all((reached & r5_light_bit(slot)) == 0u))
                    continue;
                R5WaitingLight waiting = shadowSearch[0].lights[slot];
                // No wave operation: threads of different lights can meet here.
                r5_mark_views(slot, waiting.firstView,
                    r5_lit_views(waiting, pixel, position));
            }
        }
    }
}
#endif
