// Finds the outdated shadow maps of lamps that light a pixel of the frame. Most of them
// light many pixels, so a first pass tests one pixel of each cell of the screen. The
// second pass tests all pixels, but only where a view that is still missing can be.
#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/surface.hlsl"
#include "lighting/light_tiles.hlsl"
#include "lighting/shadow_view.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_lights StructuredBuffer<R5LightRecord> lights;
XRAY_R5_BINDING_localShadows StructuredBuffer<R5LocalShadowRecord> localShadows;
#ifdef XRAY_R5_SHADOW_PARTS
XRAY_R5_BINDING_shadowViews StructuredBuffer<R5ShadowViewState> shadowViews;
XRAY_R5_BINDING_shadowParts RWStructuredBuffer<R5ShadowPart> shadowParts;
#else
XRAY_R5_BINDING_shadowViews RWStructuredBuffer<R5ShadowViewState> shadowViews;
XRAY_R5_BINDING_gbufferNormal Texture2D<float2> gbufferNormal;
XRAY_R5_BINDING_gbufferMaterial Texture2D<float4> gbufferMaterial;
#endif
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
#ifdef XRAY_R5_BINDING_materialSamplers
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
#endif
#include "compute/screen_cells.hlsl"

static const uint R5_SHADOWED_LIGHTS = 64u;
static const uint R5_SPOT = 1u << 31u;

// Of each light with a shadow map, which come first: the views to look for, where its light
// ends, and its first view, with a bit for a spot. A thread for each light reads them once
// for the whole group, because reading a light for each pixel took 10 ms on Intel Xe.
groupshared uint groupViews[R5_SHADOWED_LIGHTS];
groupshared uint groupFirstViews[R5_SHADOWED_LIGHTS];
groupshared float4 groupSpheres[R5_SHADOWED_LIGHTS];

void r5_load_group_light(uint index)
{
    uint waiting = 0u;
    uint firstView = 0u;
    float4 sphere = 0.0;
    uint mapCount = frameData[0].rendererSettings1.w;
    if (index < r5_light_count(frameData[0]))
    {
        R5LightRecord light = lights[index];
        sphere = float4(light.positionAndRange.xyz, r5_light_reach(light));
        if (light.projectionIndex < mapCount && any(light.colorAndSpecular.rgb > 0.0))
        {
            bool spot = light.type == XRAY_R5_LIGHT_SPOT;
            firstView = light.projectionIndex | (spot ? R5_SPOT : 0u);
            uint views = spot ? 1u : 6u;
            for (uint view = 0u; view < views; ++view)
            {
                R5LocalShadowRecord shadow = localShadows[light.projectionIndex + view];
                if (shadow.axisAndTexel.w <= 0.0)
                    continue;
                R5ShadowViewState state = shadowViews[shadow.stateIndex];
#ifdef XRAY_R5_SHADOW_PARTS
                if ((state.outdated & XRAY_R5_SHADOW_IN_PART) != 0u && state.needed != 0u)
#else
                if (state.outdated != 0u && state.needed == 0u)
#endif
                    waiting |= 1u << view;
            }
        }
    }
    groupViews[index] = waiting;
    groupFirstViews[index] = firstView;
    groupSpheres[index] = sphere;
}

// The end of the lights in the group that have views to find.
uint r5_group_light_end()
{
    uint end = 0u;
    for (uint index = 0u; index < R5_SHADOWED_LIGHTS; ++index)
        end = groupViews[index] != 0u ? index + 1u : end;
    return end;
}

#ifndef XRAY_R5_SHADOW_PARTS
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

// Marks the views of a light that light a pixel.
void r5_mark_views(uint lightIndex, uint waiting, int3 pixel, float3 position)
{
    float4 sphere = groupSpheres[lightIndex];
    float3 toLight = sphere.xyz - position;
    if (dot(toLight, toLight) >= sphere.w * sphere.w)
        return;
    uint firstView = groupFirstViews[lightIndex];
    uint views = 1u;
    if ((firstView & R5_SPOT) != 0u)
    {
        firstView &= ~R5_SPOT;
        if (!r5_in_spot(lights[lightIndex], localShadows[firstView], position, normalize(toLight)))
            return;
    }
    else
        views = r5_point_shadow_faces(toLight);
    views &= waiting;
    if (views == 0u || !r5_shadow_view_matters(
            r5_decode_normal_octahedron(gbufferNormal.Load(pixel)),
            r5_receiver_normal(r5_receiver_bits(gbufferMaterial.Load(pixel))), toLight))
        return;
    [loop]
    while (views != 0u)
    {
        uint view = firstView + firstbitlow(views);
        views &= views - 1u;
        shadowViews[localShadows[view].stateIndex].needed = 1u;
    }
}
#endif

#ifndef XRAY_R5_BINDING_materialSamplers
[numthreads(64, 1, 1)]
void cs_shadow_views_sample(uint3 dispatchThread : SV_DispatchThreadID,
    uint member : SV_GroupIndex)
{
    r5_load_group_light(member);
    GroupMemoryBarrierWithGroupSync();
    uint lightEnd = r5_group_light_end();
    R5Cell cell = r5_cell(dispatchThread.x);
    // The last cells can lie beyond the picture.
    if (lightEnd == 0u || any(cell.first >= cell.last))
        return;
    int3 pixel = int3((cell.first + cell.last) / 2u, 0);
    float3 position;
    if (!r5_lit_pixel(pixel, position))
        return;
    for (uint lightIndex = 0u; lightIndex < lightEnd; ++lightIndex)
    {
        uint waiting = groupViews[lightIndex];
        if (waiting != 0u)
            r5_mark_views(lightIndex, waiting, pixel, position);
    }
}
#else
// The waiting views that a box can touch. Its corners are relative to the light.
uint r5_views_at_box(uint lightIndex, uint waiting, float3 low, float3 high, float reach)
{
    // From the light to the box, along each axis.
    float3 gap = max(max(low, -high), 0.0);
    if (dot(gap, gap) >= reach * reach)
        return 0u;
    uint firstView = groupFirstViews[lightIndex];
    if ((firstView & R5_SPOT) == 0u)
    {
        // A view sees what is at least as far along its axis as beside it.
        float3 beside = max(gap.yxx, gap.zzy);
        bool3 ahead = high >= beside;
        bool3 behind = -low >= beside;
        return waiting & (uint(ahead.x) | uint(behind.x) << 1u | uint(ahead.y) << 2u |
            uint(behind.y) << 3u | uint(ahead.z) << 4u | uint(behind.z) << 5u);
    }
    float4x4 view = localShadows[firstView & ~R5_SPOT].viewProjection;
    float3 middle = (low + high) * 0.5 + groupSpheres[lightIndex].xyz;
    float3 extent = (high - low) * 0.5;
    float4 sides[4] = {view[3] + view[0], view[3] - view[0], view[3] + view[1], view[3] - view[1]};
    [unroll]
    for (uint side = 0u; side < 4u; ++side)
    {
        if (dot(sides[side], float4(middle, 1.0)) + dot(abs(sides[side].xyz), extent) < 0.0)
            return 0u;
    }
    return waiting;
}

uint2 r5_light_bit(uint index)
{
    uint bit = 1u << (index & 31u);
    return index < 32u ? uint2(bit, 0u) : uint2(0u, bit);
}

// Takes the first light out of a set.
uint r5_next_light(inout uint2 set)
{
    bool first = set.x != 0u;
    uint index = first ? firstbitlow(set.x) : 32u + firstbitlow(set.y);
    set = first ? uint2(set.x & (set.x - 1u), set.y) : uint2(0u, set.y & (set.y - 1u));
    return index;
}

// The lights that can reach a cell, and the box around what it shows. False if there is none.
bool r5_box_of_cell(R5Cell cell, uint lightEnd, out uint2 near, out float3 low, out float3 high)
{
    // Nothing is read for a cell whose line of sight misses all the lights.
    R5TilePlanes planes = r5_tile_planes(frameData[0], float2(cell.first), float2(cell.last));
    near = 0u;
    low = 1e9;
    high = -1e9;
    for (uint lightIndex = 0u; lightIndex < lightEnd; ++lightIndex)
    {
        float4 center = float4(groupSpheres[lightIndex].xyz, 1.0);
        float4 outside = float4(dot(planes.sides[0], center), dot(planes.sides[1], center),
            dot(planes.sides[2], center), dot(planes.sides[3], center));
        if (groupViews[lightIndex] != 0u &&
            all(outside <= groupSpheres[lightIndex].w * 1.001 + 0.02))
            near |= r5_light_bit(lightIndex);
    }
    if (all(near == 0u))
        return false;
    float2 range = r5_cell_depths(cell).xy;
    if (range.y <= 0.0)
        return false;

    float2 texel = frameData[0].resolutionAndInvResolution.zw;
    float4 edges = float4(cell.first, cell.last) * texel.xyxy * 2.0 - 1.0;
    [unroll]
    for (uint corner = 0u; corner < 8u; ++corner)
    {
        float3 position = r5_world_position(frameData[0], XRAY_R5_DRAW_DOMAIN_WORLD,
            float2((corner & 1u) != 0u ? edges.z : edges.x, (corner & 2u) != 0u ? edges.w : edges.y),
            (corner & 4u) != 0u ? range.y : range.x);
        low = min(low, position);
        high = max(high, position);
    }
    // The pixels compute their positions with other rounding errors.
    float3 camera = frameData[0].cameraPosition.xyz;
    float3 margin = 0.02 + 0.002 * max(abs(low - camera), abs(high - camera));
    low -= margin;
    high += margin;
    return true;
}

#ifndef XRAY_R5_SHADOW_PARTS
[numthreads(64, 1, 1)]
void cs_shadow_views_find(uint3 dispatchThread : SV_DispatchThreadID,
    uint member : SV_GroupIndex)
{
    r5_load_group_light(member);
    GroupMemoryBarrierWithGroupSync();
    uint lightEnd = r5_group_light_end();
    R5Cell cell = r5_cell(dispatchThread.x);
    // The last cells can lie beyond the picture.
    if (lightEnd == 0u || any(cell.first >= cell.last))
        return;
    uint2 near;
    float3 low;
    float3 high;
    if (!r5_box_of_cell(cell, lightEnd, near, low, high))
        return;
    uint lightIndex;

    uint2 reached = 0u;
    uint2 rest = near;
    [loop]
    while (any(rest != 0u))
    {
        lightIndex = r5_next_light(rest);
        float4 sphere = groupSpheres[lightIndex];
        if (r5_views_at_box(lightIndex, groupViews[lightIndex], low - sphere.xyz,
                high - sphere.xyz, sphere.w) != 0u)
            reached |= r5_light_bit(lightIndex);
    }
    if (all(reached == 0u))
        return;

    for (uint y = cell.first.y; y < cell.last.y; ++y)
    {
        for (uint x = cell.first.x; x < cell.last.x; ++x)
        {
            int3 pixel = int3(x, y, 0);
            float3 position;
            if (!r5_lit_pixel(pixel, position))
                continue;
            rest = reached;
            [loop]
            while (any(rest != 0u))
            {
                lightIndex = r5_next_light(rest);
                r5_mark_views(lightIndex, groupViews[lightIndex], pixel, position);
            }
        }
    }
}
#else
// What a group finds, for each state of a view in the order of R5ShadowPart. One thread
// brings it to the buffer, because all threads of the GPU lower the same numbers there.
static const uint R5_SHADOW_STATES = 128u;
static const int R5_NO_PART = 0x7fffffff;
groupshared int groupParts[R5_SHADOW_STATES][5];

// Extends the part of a view by what a box can show there.
void r5_add_to_part(R5LocalShadowRecord view, float3 low, float3 high)
{
    float2 first = 1.0;
    float2 last = -1.0;
    float farthest = 0.0;
    bool behind = false;
    [loop]
    for (uint corner = 0u; corner < 8u; ++corner)
    {
        float3 position = float3((corner & 1u) != 0u ? high.x : low.x,
            (corner & 2u) != 0u ? high.y : low.y, (corner & 4u) != 0u ? high.z : low.z);
        float4 clip = mul(view.viewProjection, float4(position, 1.0));
        behind = behind || clip.w < 0.01;
        float2 place = clip.xy / max(clip.w, 0.01);
        first = min(first, place);
        last = max(last, place);
        farthest = max(farthest, clip.w);
    }
    if (behind)
    {
        first = -1.0;
        last = 1.0;
    }
    if (any(first >= 1.0) || any(last <= -1.0))
        return;
    int4 edges = int4(floor(clamp(float4(first, -last), -1.0, 1.0) * XRAY_R5_SHADOW_PART_SCALE));
    InterlockedMin(groupParts[view.stateIndex][0], edges.x);
    InterlockedMin(groupParts[view.stateIndex][1], edges.y);
    InterlockedMin(groupParts[view.stateIndex][2], edges.z);
    InterlockedMin(groupParts[view.stateIndex][3], edges.w);
    InterlockedMin(groupParts[view.stateIndex][4], int(floor(-farthest * 1024.0)));
}

void r5_find_parts(uint thread)
{
    uint lightEnd = r5_group_light_end();
    R5Cell cell = r5_cell(thread);
    // The last cells can lie beyond the picture.
    if (lightEnd == 0u || any(cell.first >= cell.last))
        return;
    uint2 rest;
    float3 low;
    float3 high;
    if (!r5_box_of_cell(cell, lightEnd, rest, low, high))
        return;
    [loop]
    while (any(rest != 0u))
    {
        uint lightIndex = r5_next_light(rest);
        float4 sphere = groupSpheres[lightIndex];
        uint views = r5_views_at_box(lightIndex, groupViews[lightIndex], low - sphere.xyz,
            high - sphere.xyz, sphere.w);
        [loop]
        while (views != 0u)
        {
            uint view = (groupFirstViews[lightIndex] & ~R5_SPOT) + firstbitlow(views);
            views &= views - 1u;
            r5_add_to_part(localShadows[view], low, high);
        }
    }
}

[numthreads(64, 1, 1)]
void cs_shadow_parts(uint3 dispatchThread : SV_DispatchThreadID, uint member : SV_GroupIndex)
{
    uint state;
    uint side;
    for (state = member; state < R5_SHADOW_STATES; state += 64u)
    {
        for (side = 0u; side < 5u; ++side)
            groupParts[state][side] = R5_NO_PART;
    }
    r5_load_group_light(member);
    GroupMemoryBarrierWithGroupSync();
    r5_find_parts(dispatchThread.x);
    GroupMemoryBarrierWithGroupSync();
    for (state = member; state < R5_SHADOW_STATES; state += 64u)
    {
        if (groupParts[state][0] == R5_NO_PART)
            continue;
        // The numbers only fall, so an old one costs at most an operation too many.
        R5ShadowPart part = shadowParts[state];
        for (side = 0u; side < 4u; ++side)
        {
            if (groupParts[state][side] < part.edges[side])
                InterlockedMin(shadowParts[state].edges[side], groupParts[state][side]);
        }
        if (groupParts[state][4] < part.farthest)
            InterlockedMin(shadowParts[state].farthest, groupParts[state][4]);
    }
}
#endif
#endif
