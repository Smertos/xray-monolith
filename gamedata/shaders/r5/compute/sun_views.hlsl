// Finds which part of each shadow map of the sun the frame reads, so that the rest is not
// drawn. R4 draws all maps in full, also in a cellar.
#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/sun_maps.hlsl"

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
XRAY_R5_BINDING_gbufferNormalGloss Texture2D<float4> gbufferNormalGloss;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
#include "compute/screen_cells.hlsl"

// The levels store how much of the sky each surface sees. What sees none of it cannot see
// the sun either. It has 8 bits, and compression adds a little to 0.
static const float R5_SEES_SKY = 2.5 / 255.0;

bool r5_cell_sees_sky(R5Cell cell)
{
    float most = 0.0;
    float2 texel = frameData[0].resolutionAndInvResolution.zw;
    for (uint y = cell.first.y; y < cell.last.y; y += 2u)
    {
        for (uint x = cell.first.x; x < cell.last.x; x += 2u)
        {
            float4 hemi = gbufferNormalGloss.GatherAlpha(
                materialSamplers[XRAY_R5_SAMPLER_POINT_CLAMP], (float2(x, y) + 1.0) * texel);
            most = max(most, max(max(hemi.x, hemi.y), max(hemi.z, hemi.w)));
        }
    }
    return most > R5_SEES_SKY;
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

[numthreads(64, 1, 1)]
void cs_sun_views(uint3 dispatchThread : SV_DispatchThreadID)
{
    uint maps = sunShadowData[0].settings.x;
    R5Cell cell = r5_cell(dispatchThread.x);
    // The last cells can lie beyond the picture.
    if (maps == 0u || any(cell.first >= cell.last))
        return;
    float3 depths = r5_cell_depths(cell);
    // Others may have found it already, and then this read may be late. That only costs time.
    if (sunViews[0].seesSky == 0u && (frameData[0].sunDirection.w > 0.0 || depths.z > 0.0 ||
            r5_cell_sees_sky(cell)))
        sunViews[0].seesSky = 1u;

    // The distances of the pixels lie between these, along the four corners of the cell.
    float3 camera = frameData[0].cameraPosition.xyz;
    float2 texel = frameData[0].resolutionAndInvResolution.zw;
    float4 corners = float4(cell.first, cell.last) * texel.xyxy * 2.0 - 1.0;
    float3 rays[4];
    float nearest = 1e9;
    float farthest = 0.0;
    uint corner;
    [unroll]
    for (corner = 0u; corner < 4u; ++corner)
    {
        float2 ndc = float2((corner & 1u) != 0u ? corners.z : corners.x,
            (corner & 2u) != 0u ? corners.w : corners.y);
        float3 far = r5_unproject(frameData[0].inverseViewProjection, ndc, depths.y) - camera;
        rays[corner] = normalize(far);
        farthest = max(farthest, length(far));
        nearest = min(nearest, length(
            r5_unproject(frameData[0].inverseViewProjection, ndc, depths.x) - camera));
    }
    nearest = nearest * 0.998 - 0.02;
    farthest = depths.y > 0.0 ? farthest * 1.002 + 0.02 : -1.0;

    R5SunShadowData shadow = sunShadowData[0];
    float4x4 projections[3] = {
        shadow.viewProjection0, shadow.viewProjection1, shadow.viewProjection2};
    // Surfaces that are nearer use only the maps before; see r5_sun_map_share.
    float unserved = nearest;
    [unroll]
    for (uint cascade = 0u; cascade < 3u; ++cascade)
    {
        float from = unserved;
        float to = min(farthest, shadow.splitDistances[cascade]);
        [branch]
        if (cascade < 2u)
        {
            // The rays leave the map, and before that the part that only this map serves.
            float leaves = 0.0;
            float alone = shadow.splitDistances[cascade] - shadow.transitionWidths[cascade];
            [unroll]
            for (corner = 0u; corner < 4u; ++corner)
            {
                leaves = max(leaves, r5_sun_map_exit(projections[cascade], camera,
                    rays[corner], R5_SUN_MAP_END));
                alone = min(alone, r5_sun_map_exit(projections[cascade], camera,
                    rays[corner], R5_SUN_MAP_END - R5_SUN_MAP_BLEND));
            }
            to = min(to, leaves * 1.002 + 0.02);
            unserved = max(unserved, alone * 0.998 - 0.02);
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
        int4 edges = R5_NO_EDGE;
        int depth = R5_NO_EDGE;
        if (from <= to && (maps & (1u << cascade)) != 0u)
        {
            float3 low = 2.0;
            float3 high = -2.0;
            [unroll]
            for (corner = 0u; corner < 4u; ++corner)
            {
                float3 first = mul(projections[cascade],
                    float4(camera + rays[corner] * from, 1.0)).xyz;
                float3 last = mul(projections[cascade],
                    float4(camera + rays[corner] * to, 1.0)).xyz;
                low = min(low, min(first, last));
                high = max(high, max(first, last));
            }
            float deeper = reach.y * length(projections[cascade][2].xyz);
            edges = int4(floor(clamp(float4(low.xy, -high.xy) - 2.0 * reach.x, -1.0, 1.0) *
                XRAY_R5_SUN_VIEW_SCALE));
            depth = int(floor(-saturate(high.z + deeper) * XRAY_R5_SUN_VIEW_SCALE));
        }
        edges = WaveActiveMin(edges);
        depth = WaveActiveMin(depth);
        if (WaveIsFirstLane() && edges.x != R5_NO_EDGE)
        {
            InterlockedMin(sunViews[cascade].edges.x, edges.x);
            InterlockedMin(sunViews[cascade].edges.y, edges.y);
            InterlockedMin(sunViews[cascade].edges.z, edges.z);
            InterlockedMin(sunViews[cascade].edges.w, edges.w);
            InterlockedMin(sunViews[cascade].farthest, depth);
        }
    }
}
#endif
