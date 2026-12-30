// Finds which part of each shadow map of the sun the frame reads, so that the rest is not
// drawn. R4 draws all maps in full, also in a cellar.
#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/sun_maps.hlsl"
#include "common/view_ray.hlsl"

XRAY_R5_BINDING_sunViews RWStructuredBuffer<R5SunViewState> sunViews;
static const int R5_NO_EDGE = 0x7fffffff;

#ifndef XRAY_R5_BINDING_sceneDepth
[numthreads(64, 1, 1)]
void cs_sun_views_begin(uint3 dispatchThread : SV_DispatchThreadID)
{
    if (dispatchThread.x >= 3u)
        return;
    R5SunViewState state = (R5SunViewState)0;
    // Halved, so that minus this value is still an integer.
    state.edges = R5_NO_EDGE / 2;
    state.farthest = R5_NO_EDGE / 2;
    sunViews[dispatchThread.x] = state;
}
#else
XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_sunShadowData StructuredBuffer<R5SunShadowData> sunShadowData;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_gbufferMaterial Texture2D<float4> gbufferMaterial;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
#include "compute/screen_cells.hlsl"

// The levels store how much of the sky each surface sees. What sees none of it cannot see
// the sun either. It has 8 bits, and compression adds a little to 0.
static const float R5_SEES_SKY = 2.5 / 255.0;

bool r5_cell_sees_sky(R5Cell cell)
{
    float4 most = 0.0;
    for (uint y = cell.first.y; y < cell.last.y; y += 4u)
    {
        for (uint x = cell.first.x; x < cell.last.x; x += 4u)
        {
            R5CellGathers gathers = r5_cell_gathers(cell, uint2(x, y));
            [unroll]
            for (uint index = 0u; index < 4u; ++index)
                most = max(most, gbufferMaterial.GatherBlue(
                    materialSamplers[XRAY_R5_SAMPLER_POINT_CLAMP], gathers.uv[index]));
        }
    }
    return -r5_smallest(-most) > R5_SEES_SKY;
}

// How far r5_sun_shadow of deferred_light.hlsl reads around a receiver, in texture
// coordinates, and how far it moves it toward the sun or away from it, in metres.
float2 r5_sun_view_reach(uint cascade)
{
    R5SunShadowData shadow = sunShadowData[0];
    float inverseExtent = shadow.inverseExtents[cascade];
    // The offset fits 1.5 texels on both axes.
    float texel = shadow.normalOffsets[cascade] / 2.1213203 * inverseExtent;
    float radius = shadow.settings.z > 1u ? float(r5_soft_sun_radius(
        5.0 / float(max(shadow.settings.w, 1u)) * R5_SUN_MAPS_OF_R4[cascade] *
        inverseExtent / texel)) : 0.5;
    // The soft filter moves a receiver a third farther than the other one.
    float offset = shadow.normalOffsets[cascade] * (shadow.settings.z > 1u ? 2.0 / 1.5 : 1.0);
    return float2(offset * inverseExtent + (radius + 3.0) * texel, offset);
}

// What a group finds, in the order of R5SunViewState. Only one thread of it goes to the
// buffer, because all threads of the GPU lower the same few numbers there. Waiting for
// each other took most of the time of this pass on Intel Xe.
groupshared int groupLimits[3][5];

void r5_find_sun_views(uint thread);

void r5_find_wanted_sun(uint thread)
{
    R5Cell cell = r5_cell(thread);
    if (sunShadowData[0].settings.x == 0u || sunViews[0].wanted != 0u ||
        any(cell.first >= cell.last))
        return;
    if (r5_cell_depths(cell).z > 0.0 || r5_cell_sees_sky(cell))
        sunViews[0].wanted = 1u;
}

[numthreads(64, 1, 1)]
void cs_sun_views(uint3 dispatchThread : SV_DispatchThreadID, uint member : SV_GroupIndex)
{
    // Then nothing reads the maps, and the engine only asks whether it must bring the
    // casters back.
    if (frameData[0].sunDirection.w < 0.0)
    {
        r5_find_wanted_sun(dispatchThread.x);
        return;
    }
    if (member < 15u)
        groupLimits[member / 5u][member % 5u] = R5_NO_EDGE;
    GroupMemoryBarrierWithGroupSync();
    r5_find_sun_views(dispatchThread.x);
    GroupMemoryBarrierWithGroupSync();
    if (member >= 3u)
        return;
    int limits[5] = groupLimits[member];
    // The numbers only fall. An old one that a thread reads here is too large, and then it
    // lowers the number for nothing.
    R5SunViewState state = sunViews[member];
    if (limits[0] < state.edges.x)
        InterlockedMin(sunViews[member].edges.x, limits[0]);
    if (limits[1] < state.edges.y)
        InterlockedMin(sunViews[member].edges.y, limits[1]);
    if (limits[2] < state.edges.z)
        InterlockedMin(sunViews[member].edges.z, limits[2]);
    if (limits[3] < state.edges.w)
        InterlockedMin(sunViews[member].edges.w, limits[3]);
    if (limits[4] < state.farthest)
        InterlockedMin(sunViews[member].farthest, limits[4]);
}

// The squared lengths of four rays.
float4 r5_ray_square(R5ViewRays rays, float4 across, float4 upward)
{
    float4 x = rays.forward.x + across * rays.right.x + upward * rays.up.x;
    float4 y = rays.forward.y + across * rays.right.y + upward * rays.up.y;
    float4 z = rays.forward.z + across * rays.right.z + upward * rays.up.z;
    return x * x + y * y + z * z;
}

void r5_find_sun_views(uint thread)
{
    uint maps = sunShadowData[0].settings.x;
    R5Cell cell = r5_cell(thread);
    // The last cells can lie beyond the picture.
    if (maps == 0u || any(cell.first >= cell.last))
        return;
    float3 depths = r5_cell_depths(cell);
    // Others may have found it already, and then this read may be late. That only costs time.
    if (sunViews[0].seesSky == 0u && (frameData[0].sunDirection.w > 0.0 || depths.z > 0.0 ||
            r5_cell_sees_sky(cell)))
        sunViews[0].seesSky = 1u;

    // Along the four corners of the cell. A pixel lies at camera + ray * its view depth,
    // and the distances of its pixels lie between these.
    R5ViewRays rays = r5_view_rays(frameData[0]);
    float2 texel = frameData[0].resolutionAndInvResolution.zw;
    float4 corners = float4(cell.first, cell.last) * texel.xyxy * 2.0 - 1.0;
    float4 across = corners.xzxz;
    float4 upward = corners.yyww;
    float4 lengths = sqrt(r5_ray_square(rays, across, upward));
    float nearest = r5_smallest(lengths) * r5_world_view_depth(frameData[0], depths.x);
    float farthest = -r5_smallest(-lengths) * r5_world_view_depth(frameData[0], depths.y);
    nearest = nearest * 0.998 - 0.02;
    farthest = depths.y > 0.0 ? farthest * 1.002 + 0.02 : -1.0;
    float4 perMetre = 1.0 / lengths;

    R5SunShadowData shadow = sunShadowData[0];
    float4x4 projections[3] = {
        shadow.viewProjection0, shadow.viewProjection1, shadow.viewProjection2};
    float4 camera = float4(frameData[0].cameraPosition.xyz, 1.0);
    // Surfaces that are nearer use only the maps before; see r5_sun_map_share.
    float unserved = nearest;
    [unroll]
    for (uint cascade = 0u; cascade < 3u; ++cascade)
    {
        // The camera, and one metre along each ray, in the map.
        float4x4 projection = projections[cascade];
        float3 start = mul(projection, camera).xyz;
        float3x3 turn = (float3x3)projection;
        R5ViewRays inMap;
        inMap.forward = mul(turn, rays.forward);
        inMap.right = mul(turn, rays.right);
        inMap.up = mul(turn, rays.up);
        float4 stepX = (inMap.forward.x + across * inMap.right.x + upward * inMap.up.x) * perMetre;
        float4 stepY = (inMap.forward.y + across * inMap.right.y + upward * inMap.up.y) * perMetre;
        float4 stepZ = (inMap.forward.z + across * inMap.right.z + upward * inMap.up.z) * perMetre;

        float from = unserved;
        float to = min(farthest, shadow.splitDistances[cascade]);
        [branch]
        if (cascade < 2u)
        {
            // The rays leave the map, and before that the part that only this map serves.
            float4 perX = 1.0 / max(abs(stepX), 0.000001);
            float4 perY = 1.0 / max(abs(stepY), 0.000001);
            float4 startX = start.x * sign(stepX);
            float4 startY = start.y * sign(stepY);
            float4 leaves = min((R5_SUN_MAP_END - startX) * perX, (R5_SUN_MAP_END - startY) * perY);
            const float part = R5_SUN_MAP_END - R5_SUN_MAP_BLEND;
            float4 alone = min((part - startX) * perX, (part - startY) * perY);
            to = min(to, max(-r5_smallest(-leaves), 0.0) * 1.002 + 0.02);
            unserved = max(unserved, min(r5_smallest(alone), shadow.splitDistances[cascade] -
                shadow.transitionWidths[cascade]) * 0.998 - 0.02);
        }
        float2 reach = r5_sun_view_reach(cascade);
        // The sun shafts look up the whole way to each surface in the last map. The way to
        // the hands is not on these rays, but short.
        if (cascade == 2u && frameData[0].sunShafts.x > 0.0)
        {
            from = 0.0;
            to = farthest;
            reach += float2(shadow.inverseExtents.z, 1.0);
        }
        // The smallest x and y, minus the largest x and y, and minus the largest depth. 2 is
        // beyond every map.
        float4 sides = 2.0;
        float back = 2.0;
        if (from <= to && (maps & (1u << cascade)) != 0u)
        {
            // The ends of the four rays bound everything between them.
            float4 nearX = stepX * from, farX = stepX * to;
            float4 nearY = stepY * from, farY = stepY * to;
            sides = float4(
                start.x + r5_smallest(min(nearX, farX)), start.y + r5_smallest(min(nearY, farY)),
                r5_smallest(-max(nearX, farX)) - start.x, r5_smallest(-max(nearY, farY)) - start.y);
            back = r5_smallest(-max(stepZ * from, stepZ * to)) - start.z;
        }
        sides = WaveActiveMin(sides);
        back = WaveActiveMin(back);
        float deeper = reach.y * length(projection[2].xyz);
        int4 edges = int4(floor(clamp(sides - 2.0 * reach.x, -1.0, 1.0) * XRAY_R5_SUN_VIEW_SCALE));
        int depth = int(floor(-saturate(deeper - back) * XRAY_R5_SUN_VIEW_SCALE));
        if (WaveIsFirstLane() && sides.x < 2.0)
        {
            InterlockedMin(groupLimits[cascade][0], edges.x);
            InterlockedMin(groupLimits[cascade][1], edges.y);
            InterlockedMin(groupLimits[cascade][2], edges.z);
            InterlockedMin(groupLimits[cascade][3], edges.w);
            InterlockedMin(groupLimits[cascade][4], depth);
        }
    }
}
#endif
