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
XRAY_R5_BINDING_shadowViews RWStructuredBuffer<R5ShadowViewState> shadowViews;
XRAY_R5_BINDING_gbufferAlbedo Texture2D<float4> gbufferAlbedo;
XRAY_R5_BINDING_gbufferNormalGloss Texture2D<float4> gbufferNormalGloss;
XRAY_R5_BINDING_gbufferMaterial Texture2D<float4> gbufferMaterial;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
#ifdef XRAY_R5_BINDING_materialSamplers
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
#endif

static const uint2 R5_CELLS = uint2(256u, 144u);
static const uint R5_SHADOWED_LIGHTS = 64u;
static const uint R5_SPOT = 1u << 31u;

// Of each light with a shadow map, which come first: the views that wait, where its light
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
                if (state.outdated != 0u && state.needed == 0u)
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

struct R5Cell
{
    uint2 first;
    uint2 last;
};

// A group covers 8x8 cells.
R5Cell r5_cell(uint thread)
{
    uint group = thread / 64u;
    uint member = thread % 64u;
    uint2 groups = R5_CELLS / 8u;
    uint2 cell = uint2(group % groups.x, group / groups.x) * 8u + uint2(member % 8u, member / 8u);
    uint2 resolution = uint2(frameData[0].resolutionAndInvResolution.xy);
    uint2 size = (resolution + R5_CELLS - 1u) / R5_CELLS;
    R5Cell result;
    result.first = min(cell * size, resolution);
    result.last = min(result.first + size, resolution);
    return result;
}

// The position that the lamps light, or false for the sky.
bool r5_lit_pixel(int3 pixel, out float3 position)
{
    position = 0.0;
    float depth = sceneDepth.Load(pixel);
    if (r5_is_sky(depth))
        return false;
    // Only the hands are this near.
    uint domain = XRAY_R5_DRAW_DOMAIN_WORLD;
    [branch]
    if (depth <= XRAY_R5_HUD_DEPTH_SCALE)
        domain = r5_decode_draw_domain(gbufferAlbedo.Load(pixel).a);
    float2 ndc = (float2(pixel.xy) + 0.5) *
        frameData[0].resolutionAndInvResolution.zw * 2.0 - 1.0;
    position = r5_lit_position(frameData[0], domain, ndc, depth);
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
            r5_decode_normal_octahedron(gbufferNormalGloss.Load(pixel).xy),
            r5_decode_normal_octahedron(gbufferMaterial.Load(pixel).zw), toLight))
        return;
    [loop]
    while (views != 0u)
    {
        uint view = firstView + firstbitlow(views);
        views &= views - 1u;
        shadowViews[localShadows[view].stateIndex].needed = 1u;
    }
}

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
float r5_smallest(float4 values)
{
    return min(min(values.x, values.y), min(values.z, values.w));
}

// See r5_lit_position.
float r5_depth_of_hands(uint domain, float depth)
{
    float4 clip = mul(frameData[0].viewProjection,
        float4(r5_world_position(frameData[0], domain, 0.0, depth), 1.0));
    return clip.z / clip.w;
}

// The nearest and the farthest depth of a cell, as if the hands belonged to the world. The
// second one is 0 if the cell shows only the sky.
float2 r5_cell_depths(R5Cell cell)
{
    // x: nearest, y: one minus the farthest. The hands have a depth range of their own.
    float2 world = 1.0;
    float2 hands = 1.0;
    float2 texel = frameData[0].resolutionAndInvResolution.zw;
    for (uint y = cell.first.y; y < cell.last.y; y += 2u)
    {
        for (uint x = cell.first.x; x < cell.last.x; x += 2u)
        {
            float4 depths = sceneDepth.GatherRed(
                materialSamplers[XRAY_R5_SAMPLER_POINT_CLAMP], (float2(x, y) + 1.0) * texel);
            float4 inHands = step(depths, XRAY_R5_HUD_DEPTH_SCALE);
            // The sky is at 1 and changes nothing.
            float4 sky = step(1.0, depths);
            world = min(world, float2(r5_smallest(max(depths, inHands)),
                r5_smallest(max(1.0 - depths, max(inHands, sky)))));
            hands = min(hands, float2(r5_smallest(max(depths, 1.0 - inHands)),
                r5_smallest(max(1.0 - depths, 1.0 - inHands))));
        }
    }
    float2 range = float2(world.x, 1.0 - world.y);
    if (hands.x < 1.0)
    {
        [unroll]
        for (uint domain = XRAY_R5_DRAW_DOMAIN_HUD; domain <= XRAY_R5_DRAW_DOMAIN_CAMERA_HUD;
             ++domain)
        {
            range.x = min(range.x, r5_depth_of_hands(domain, hands.x));
            range.y = max(range.y, r5_depth_of_hands(domain, 1.0 - hands.y));
        }
    }
    return range;
}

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
    // Nothing is read for a cell whose line of sight misses all the lights.
    R5TilePlanes planes = r5_tile_planes(frameData[0], float2(cell.first), float2(cell.last));
    uint2 near = 0u;
    uint lightIndex;
    for (lightIndex = 0u; lightIndex < lightEnd; ++lightIndex)
    {
        float4 center = float4(groupSpheres[lightIndex].xyz, 1.0);
        float4 outside = float4(dot(planes.sides[0], center), dot(planes.sides[1], center),
            dot(planes.sides[2], center), dot(planes.sides[3], center));
        if (groupViews[lightIndex] != 0u &&
            all(outside <= groupSpheres[lightIndex].w * 1.001 + 0.02))
            near |= r5_light_bit(lightIndex);
    }
    if (all(near == 0u))
        return;
    float2 range = r5_cell_depths(cell);
    if (range.y <= 0.0)
        return;

    float2 texel = frameData[0].resolutionAndInvResolution.zw;
    float4 edges = float4(cell.first, cell.last) * texel.xyxy * 2.0 - 1.0;
    float3 low = 1e9;
    float3 high = -1e9;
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
#endif
