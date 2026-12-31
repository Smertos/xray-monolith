#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
#ifdef XRAY_R5_BINDING_sunShadowData
XRAY_R5_BINDING_sunShadowData StructuredBuffer<R5SunShadowData> sunShadowData;
XRAY_R5_BINDING_sunViews StructuredBuffer<R5SunViewState> sunViews;
#endif
XRAY_R5_BINDING_instances StructuredBuffer<R5InstanceRecord> instances;
XRAY_R5_BINDING_sourceDraws StructuredBuffer<R5DrawRecord> sourceDraws;
#ifdef XRAY_R5_BINDING_visibleDraws
XRAY_R5_BINDING_visibleDraws RWStructuredBuffer<R5DrawRecord> visibleDraws;
#endif
#ifdef XRAY_R5_BINDING_indirectDraws
XRAY_R5_BINDING_indirectDraws RWStructuredBuffer<R5IndexedIndirectDraw> indirectDraws;
XRAY_R5_BINDING_visibleDrawCount RWStructuredBuffer<uint> visibleDrawCount;
#endif
#ifdef XRAY_R5_BINDING_drawnFirst
// The camera draws its solid things in two parts: first what the last frame showed, and
// then what the depth of the first part does not hide.
XRAY_R5_BINDING_boxes StructuredBuffer<R5DrawBox> boxes;
// For each draw of the scene, 1 if it is in the first part.
XRAY_R5_BINDING_drawnFirst RWStructuredBuffer<float> drawnFirst;
// 1 for what the last frame showed. Two draws can share a place: that only decides
// which part they are in.
XRAY_R5_BINDING_shown RWStructuredBuffer<float> shown;

uint r5_place_in_shown(R5DrawRecord draw, R5InstanceRecord instance)
{
    uint hash = draw.firstIndex * 0x9e3779b1u ^ uint(draw.vertexOffset) * 0x85ebca77u ^ draw.indexCount;
    hash = (hash ^ asuint(instance.worldRow0.w)) * 0xc2b2ae3du;
    hash = (hash ^ asuint(instance.worldRow1.w)) * 0x27d4eb2fu;
    hash = (hash ^ asuint(instance.worldRow2.w)) * 0x165667b1u;
    return (hash ^ hash >> 15u) >> 16u;
}

// Only things of the world with known bounds can be left out.
bool r5_can_be_hidden(R5DrawRecord draw, R5DrawBox box)
{
    return (draw.flags & XRAY_R5_DRAW_DOMAIN_MASK) == XRAY_R5_DRAW_DOMAIN_WORLD &&
        r5_draw_family(draw) != XRAY_R5_FAMILY_LOD && box.extent.x >= 0.0;
}
#endif
#ifdef XRAY_R5_BINDING_farthestDepths
XRAY_R5_BINDING_farthestDepths StructuredBuffer<float> farthestDepths;
#include "compute/screen_cells.hlsl"
#endif
#ifdef XRAY_R5_BINDING_nearSolidIndirectDraws
XRAY_R5_BINDING_nearSolidIndirectDraws RWStructuredBuffer<R5IndexedIndirectDraw> nearSolidIndirectDraws;
XRAY_R5_BINDING_nearSolidDrawCount RWStructuredBuffer<uint> nearSolidDrawCount;
#endif
#ifdef XRAY_R5_BINDING_nearLeafIndirectDraws
XRAY_R5_BINDING_nearLeafIndirectDraws RWStructuredBuffer<R5IndexedIndirectDraw> nearLeafIndirectDraws;
XRAY_R5_BINDING_nearLeafDrawCount RWStructuredBuffer<uint> nearLeafDrawCount;
XRAY_R5_BINDING_farLeafDraws RWStructuredBuffer<R5DrawRecord> farLeafDraws;
XRAY_R5_BINDING_farLeafDepths RWStructuredBuffer<float> farLeafDepths;
XRAY_R5_BINDING_farLeafDrawCount RWStructuredBuffer<uint> farLeafDrawCount;
#endif
#ifdef XRAY_R5_BINDING_opaqueDraws
XRAY_R5_BINDING_opaqueDraws RWStructuredBuffer<R5DrawRecord> opaqueDraws;
XRAY_R5_BINDING_opaqueIndirectDraws RWStructuredBuffer<R5IndexedIndirectDraw> opaqueIndirectDraws;
XRAY_R5_BINDING_opaqueDrawCount RWStructuredBuffer<uint> opaqueDrawCount;
XRAY_R5_BINDING_alphaDraws RWStructuredBuffer<R5DrawRecord> alphaDraws;
#ifdef XRAY_R5_BINDING_alphaDepths
XRAY_R5_BINDING_alphaDepths RWStructuredBuffer<float> alphaDepths;
#else
XRAY_R5_BINDING_alphaIndirectDraws RWStructuredBuffer<R5IndexedIndirectDraw> alphaIndirectDraws;
#endif
XRAY_R5_BINDING_alphaDrawCount RWStructuredBuffer<uint> alphaDrawCount;
#endif

#ifdef XRAY_R5_BINDING_localShadows
XRAY_R5_BINDING_localShadows StructuredBuffer<R5LocalShadowRecord> localShadows;
XRAY_R5_BINDING_shadowViews StructuredBuffer<R5ShadowViewState> shadowViews;
XRAY_R5_BINDING_levelOpaqueDraws RWStructuredBuffer<R5DrawRecord> levelOpaqueDraws;
XRAY_R5_BINDING_levelOpaqueIndirectDraws RWStructuredBuffer<R5IndexedIndirectDraw> levelOpaqueIndirectDraws;
XRAY_R5_BINDING_levelOpaqueDrawCount RWStructuredBuffer<uint> levelOpaqueDrawCount;
XRAY_R5_BINDING_levelAlphaDraws RWStructuredBuffer<R5DrawRecord> levelAlphaDraws;
XRAY_R5_BINDING_levelAlphaIndirectDraws RWStructuredBuffer<R5IndexedIndirectDraw> levelAlphaIndirectDraws;
XRAY_R5_BINDING_levelAlphaDrawCount RWStructuredBuffer<uint> levelAlphaDrawCount;
#endif

XRAY_R5_PUSH_CONSTANT struct R5CullConstants
{
    uint drawCount;
    uint viewIndex;
} cullConstants;

// Grass casts only where the caller allows it.
bool r5_casts_light_shadow(R5DrawRecord draw)
{
    uint family = r5_draw_family(draw);
    return (draw.flags & (XRAY_R5_DRAW_DOMAIN_MASK |
            XRAY_R5_DRAW_CAMERA_ONLY)) == XRAY_R5_DRAW_DOMAIN_WORLD &&
        (family == XRAY_R5_FAMILY_RIGID_OPAQUE ||
            family == XRAY_R5_FAMILY_RIGID_ALPHA_TEST ||
            family == XRAY_R5_FAMILY_SKINNED_OPAQUE ||
            family == XRAY_R5_FAMILY_SKINNED_ALPHA_TEST ||
            family == XRAY_R5_FAMILY_TREE ||
            family == XRAY_R5_FAMILY_TERRAIN ||
            family == XRAY_R5_FAMILY_LOD);
}

// What only lamps have asked for. The sun must not see it, because it comes and goes with the
// maps that are drawn.
bool r5_only_for_lamps(R5DrawRecord draw)
{
    uint both = XRAY_R5_DRAW_SHADOW_ONLY | XRAY_R5_DRAW_CAMERA_ONLY;
    return (draw.flags & both) == both;
}

// Measures from each side of the view, so that no sphere counts as larger than it is.
bool r5_sphere_visible(float4x4 viewProjection, float4 sphere)
{
    if (sphere.w < 0.0)
        return true;
    [unroll]
    for (uint side = 0u; side < 6u; ++side)
    {
        float4 plane = viewProjection[3] +
            ((side & 1u) != 0u ? -1.0 : 1.0) * viewProjection[side >> 1u];
        // One centimetre for rounding, and more at the far plane, which is the least exact.
        float reach = (sphere.w + 0.01) * length(plane.xyz) + 0.001;
        if (dot(plane, float4(sphere.xyz, 1.0)) < -reach)
            return false;
    }
    return true;
}

#ifdef XRAY_R5_BINDING_opaqueDraws
// Both copies of a leaf give the same shadow, so a shadow map draws only the first.
uint r5_caster_index_count(R5DrawRecord draw)
{
    return (draw.flags & XRAY_R5_DRAW_COPIES) != 0u ? draw.indexCount / 2u : draw.indexCount;
}

// "depth" is that of the nearest point to the sun.
void r5_emit_caster(R5DrawRecord draw, float depth)
{
    // The draw family describes geometry, not coverage. Only the material knows
    // whether the opaque stream, which has no fragment stage, may draw it.
    uint streamIndex;
    if ((draw.surface & XRAY_R5_SURFACE_CUTOUT) != 0u)
    {
        InterlockedAdd(alphaDrawCount[0], 1u, streamIndex);
        if (streamIndex >= XRAY_R5_MAX_DRAWS)
            return;
        alphaDraws[streamIndex] = draw;
#ifdef XRAY_R5_BINDING_alphaDepths
        // cs_order_leaves makes the commands of the sun.
        alphaDepths[streamIndex] = depth;
#else
        alphaIndirectDraws[streamIndex] = r5_indexed_command(draw, streamIndex);
#endif
    }
    else
    {
        InterlockedAdd(opaqueDrawCount[0], 1u, streamIndex);
        if (streamIndex >= XRAY_R5_MAX_DRAWS)
            return;
        opaqueDraws[streamIndex] = draw;
        opaqueIndirectDraws[streamIndex] = r5_indexed_command(draw, streamIndex);
    }
}
#endif

#ifdef XRAY_R5_BINDING_nearLeafIndirectDraws
// Close leaves cover many pixels with few triangles, so it pays to draw their
// depth first. Beyond this distance, triangles cost more than pixels.
static const float NearLeafDistance = 40.0;

// The depth pass reads the alpha at the plain texture coordinate, without the
// parallax and the second picture of a far tree.
bool r5_near_leaf(R5DrawRecord draw, float4 sphere)
{
    return (draw.flags & XRAY_R5_DRAW_DOMAIN_MASK) == XRAY_R5_DRAW_DOMAIN_WORLD &&
        r5_draw_family(draw) != XRAY_R5_FAMILY_LOD &&
        (draw.surface & XRAY_R5_SURFACE_RELIEF) == 0u &&
        sphere.w >= 0.0 &&
        distance(frameData[0].cameraPosition.xyz, sphere.xyz) - sphere.w < NearLeafDistance;
}
#endif

#ifdef XRAY_R5_BINDING_nearSolidIndirectDraws
// Solid surfaces cost much for each pixel, and near ones hide most of the others. So
// their depth comes first, for few triangles: far ones have many and hide little.
static const float NearSolidDistance = 40.0;

bool r5_near_solid(R5DrawRecord draw, float4 sphere)
{
    // The hands are always near, and their spheres do not measure from the same point.
    float nearest = (draw.flags & XRAY_R5_DRAW_DOMAIN_MASK) != XRAY_R5_DRAW_DOMAIN_WORLD ? 0.0 :
        distance(frameData[0].cameraPosition.xyz, sphere.xyz) - sphere.w;
    return nearest < NearSolidDistance;
}
#endif

#ifdef XRAY_R5_BINDING_sunShadowData
// Whether the shadow of a caster can fall on something that the frame shows.
bool r5_reaches_sun_view(float4x4 viewProjection, float4 sphere, R5SunView view)
{
    float3 center = mul(viewProjection, float4(sphere.xyz, 1.0)).xyz;
    float3 reach = sphere.w * float3(length(viewProjection[0].xyz),
        length(viewProjection[1].xyz), length(viewProjection[2].xyz));
    return sphere.w < 0.0 || (all(center.xy + reach.xy >= view.bounds.xy) &&
        all(center.xy - reach.xy <= view.bounds.zw) && center.z - reach.z <= view.farthest);
}
#endif

#ifdef XRAY_R5_BINDING_farthestDepths
// Whether no pixel can show the box of a draw: solid things hide it, or it lies beside the
// picture or between the centers of the pixels, where a GPU draws nothing.
bool r5_box_unseen(R5DrawBox box)
{
    if (box.extent.x < 0.0)
        return false;
    // The vertices have other rounding errors.
    float3 extent = box.extent.xyz + 0.01;
    float4x4 viewProjection = frameData[0].viewProjection;
    float2 low = 1e9;
    float2 high = -1e9;
    float nearest = 1.0;
    [loop]
    for (uint corner = 0u; corner < 8u; ++corner)
    {
        float3 side = float3((corner & 1u) != 0u ? 1.0 : -1.0, (corner & 2u) != 0u ? 1.0 : -1.0,
            (corner & 4u) != 0u ? 1.0 : -1.0);
        float4 clip = mul(viewProjection, float4(box.center.xyz + side * extent, 1.0));
        if (clip.w < 0.1)
            return false;
        float3 place = clip.xyz / clip.w;
        low = min(low, place.xy);
        high = max(high, place.xy);
        nearest = min(nearest, place.z);
    }
    nearest -= 0.000001;
    uint2 resolution = uint2(frameData[0].resolutionAndInvResolution.xy);
    float2 last = float2(resolution) - 1.0;
    low = (low * 0.5 + 0.5) * float2(resolution);
    high = (high * 0.5 + 0.5) * float2(resolution);
    // The first and the last pixel whose center is in the box. A GPU rounds the corners of
    // triangles by less than 0.01 pixels.
    if (any(max(ceil(low - 0.51), 0.0) > min(floor(high - 0.49), last)))
        return true;
    // The pixels that the box touches, and one more on each side.
    float2 size = float2(r5_cell_size(resolution));
    uint2 first = uint2(clamp(low - 1.0, 0.0, last) / size);
    uint2 end = uint2(clamp(high + 1.0, 0.0, last) / size);
    uint start = 0u;
    uint row = R5_CELLS.x;
    // Large boxes look at blocks of 8x8 cells, and the largest ones count as visible.
    if (any(end - first >= 8u))
    {
        first /= 8u;
        end /= 8u;
        start = R5_CELLS.x * R5_CELLS.y;
        row = R5_CELLS.x / 8u;
        if (any(end - first >= 8u))
            return false;
    }
    [loop]
    for (uint y = first.y; y <= end.y; ++y)
    {
        [loop]
        for (uint x = first.x; x <= end.x; ++x)
        {
            if (farthestDepths[start + y * row + x] >= nearest)
                return false;
        }
    }
    return true;
}

// The second part of the solid things, and all leaves.
[numthreads(64, 1, 1)]
void cs_cull_rest(uint3 dispatchThread : SV_DispatchThreadID)
{
    uint drawIndex = dispatchThread.x;
    if (drawIndex >= cullConstants.drawCount)
        return;
    R5DrawRecord draw = sourceDraws[drawIndex];
    if ((draw.flags & XRAY_R5_DRAW_SHADOW_ONLY) != 0u)
        return;
    R5InstanceRecord instance = instances[r5_draw_instance(draw)];
    float4 sphere = instance.boundingSphere;
    sphere.xyz -= r5_draw_origin(frameData[0], draw.flags);
    float4x4 viewProjection = r5_draw_view_projection(frameData[0], draw.flags);
    if (!r5_sphere_visible(viewProjection, sphere))
        return;
    R5DrawBox box = boxes[r5_draw_instance(draw)];
    bool testable = r5_can_be_hidden(draw, box);
    bool hidden = testable && r5_box_unseen(box);
    uint streamIndex;
    if ((draw.surface & XRAY_R5_SURFACE_CUTOUT) == 0u)
    {
        if (!testable)
            return;
        shown[r5_place_in_shown(draw, instance)] = hidden ? 0.0 : 1.0;
        float inFirstPart = drawnFirst[drawIndex];
        if (hidden || inFirstPart != 0.0)
            return;
        InterlockedAdd(visibleDrawCount[0], 1u, streamIndex);
        indirectDraws[streamIndex] = r5_indexed_command(draw, drawIndex);
        return;
    }
    if (hidden)
        return;
    // cs_order_leaves makes the commands of the far leaves.
    if (r5_near_leaf(draw, sphere))
    {
        InterlockedAdd(nearLeafDrawCount[0], 1u, streamIndex);
        nearLeafIndirectDraws[streamIndex] = r5_indexed_command(draw, drawIndex);
    }
    else
    {
        InterlockedAdd(farLeafDrawCount[0], 1u, streamIndex);
        farLeafDraws[streamIndex] = draw;
        // Of the nearest point to the camera.
        farLeafDepths[streamIndex] = sphere.w < 0.0 ? 0.0 :
            mul(viewProjection, float4(sphere.xyz, 1.0)).w -
                sphere.w * length(viewProjection[3].xyz);
    }
}
#else
[numthreads(64, 1, 1)]
void cs_cull(uint3 dispatchThread : SV_DispatchThreadID)
{
    uint drawIndex = dispatchThread.x;
    if (drawIndex >= cullConstants.drawCount)
        return;
#ifdef XRAY_R5_BINDING_drawnFirst
    drawnFirst[drawIndex] = 0.0;
#endif

    // The two views of what stops the rain.
    bool rainView = cullConstants.viewIndex == 1u || cullConstants.viewIndex == 5u;
    if (rainView && frameData[0].rainColorAndDensity.a <= 0.0001)
        return;
    if (cullConstants.viewIndex == 5u && frameData[0].wetSurfaces.x <= 0.0)
        return;

    R5DrawRecord draw = sourceDraws[drawIndex];
    uint family = r5_draw_family(draw);
    if (cullConstants.viewIndex == 0u &&
        (draw.flags & XRAY_R5_DRAW_SHADOW_ONLY) != 0u)
        return;
    if (cullConstants.viewIndex >= 1u)
    {
        bool staticBlocker =
            (draw.flags & XRAY_R5_DRAW_DOMAIN_MASK) ==
                XRAY_R5_DRAW_DOMAIN_WORLD &&
            (draw.flags & XRAY_R5_DRAW_LEVEL) != 0u &&
            (draw.flags & XRAY_R5_DRAW_DYNAMIC_GEOMETRY) == 0u && !r5_only_for_lamps(draw) &&
            (family == XRAY_R5_FAMILY_RIGID_OPAQUE ||
                family == XRAY_R5_FAMILY_RIGID_ALPHA_TEST ||
                family == XRAY_R5_FAMILY_TREE ||
                family == XRAY_R5_FAMILY_TERRAIN ||
                family == XRAY_R5_FAMILY_LOD);
        bool grassShadow = false;
#ifdef XRAY_R5_BINDING_sunShadowData
        if (!rainView)
        {
            uint cascade = 1u << (cullConstants.viewIndex - 2u);
            // Without a sun there is nothing to draw, nor for a map that no pixel reads.
            if ((sunShadowData[0].settings.x & cascade) == 0u ||
                !r5_sun_view(sunViews, cullConstants.viewIndex - 2u).needed)
                return;
            grassShadow = (sunShadowData[0].settings.y & cascade) != 0u;
        }
#endif
        bool sunCaster = r5_casts_light_shadow(draw) ||
            (family == XRAY_R5_FAMILY_DETAIL && grassShadow);
        if (rainView ? !staticBlocker : !sunCaster)
            return;
    }
    R5InstanceRecord instance = instances[r5_draw_instance(draw)];
    float4 sphere = instance.boundingSphere;
    float4x4 viewProjection = r5_draw_view_projection(frameData[0], draw.flags);
    if (cullConstants.viewIndex == 0u)
        sphere.xyz -= r5_draw_origin(frameData[0], draw.flags);
    if (cullConstants.viewIndex == 1u)
        viewProjection = frameData[0].rainViewProjection;
    else if (cullConstants.viewIndex == 5u)
        viewProjection = frameData[0].wetViewProjection;
#ifdef XRAY_R5_BINDING_sunShadowData
    else if (cullConstants.viewIndex == 2u)
        viewProjection = sunShadowData[0].viewProjection0;
    else if (cullConstants.viewIndex == 3u)
        viewProjection = sunShadowData[0].viewProjection1;
    else if (cullConstants.viewIndex == 4u)
        viewProjection = sunShadowData[0].viewProjection2;
#endif
    // The sphere of grass belongs to its rest position; see r5_place_vertex. Its stiffness is
    // at most 1. That of a tree has room for the wind.
    if (sphere.w >= 0.0 && family == XRAY_R5_FAMILY_DETAIL)
    {
        sphere.w += length(instance.vegetationColorScale.xz) *
            (abs(sphere.y - instance.worldRow1.w) + sphere.w);
    }
    if (!r5_sphere_visible(viewProjection, sphere))
        return;
#ifdef XRAY_R5_BINDING_sunShadowData
    if (!rainView)
    {
        if (!r5_reaches_sun_view(viewProjection, sphere,
                r5_sun_view(sunViews, cullConstants.viewIndex - 2u)))
            return;
    }
#endif

#ifdef XRAY_R5_BINDING_opaqueDraws
    draw.indexCount = r5_caster_index_count(draw);
    r5_emit_caster(draw, sphere.w < 0.0 ? 0.0 :
        mul(viewProjection, float4(sphere.xyz, 1.0)).z -
            sphere.w * length(viewProjection[2].xyz));
#else
    uint streamIndex;
#ifdef XRAY_R5_BINDING_nearSolidIndirectDraws
    // The solid things of the camera. cs_cull_rest has the leaves.
    R5IndexedIndirectDraw command = r5_indexed_command(draw, drawIndex);
    if ((draw.surface & XRAY_R5_SURFACE_CUTOUT) == 0u)
    {
        float shownBefore = shown[r5_place_in_shown(draw, instance)];
        R5DrawBox box = boxes[r5_draw_instance(draw)];
        if (shownBefore == 0.0 && r5_can_be_hidden(draw, box))
            return;
        drawnFirst[drawIndex] = 1.0;
        InterlockedAdd(visibleDrawCount[0], 1u, streamIndex);
        indirectDraws[streamIndex] = command;
        if (r5_near_solid(draw, sphere))
        {
            InterlockedAdd(nearSolidDrawCount[0], 1u, streamIndex);
            nearSolidIndirectDraws[streamIndex] = command;
        }
    }
#else
    InterlockedAdd(visibleDrawCount[0], 1u, streamIndex);
    visibleDraws[streamIndex] = draw;
    indirectDraws[streamIndex] = r5_indexed_command(draw, streamIndex);
#endif
#endif
}
#endif

#ifdef XRAY_R5_BINDING_localShadows
// Swaying trees belong to the level as well.
bool r5_never_moves(R5DrawRecord draw)
{
    uint family = r5_draw_family(draw);
    return (draw.flags & (XRAY_R5_DRAW_LEVEL | XRAY_R5_DRAW_DYNAMIC_GEOMETRY)) == XRAY_R5_DRAW_LEVEL &&
        (family != XRAY_R5_FAMILY_TREE || (draw.flags & XRAY_R5_DRAW_TREE_STATIC) != 0u);
}

// Like r5_emit_caster, for the image that keeps the shadows of the level.
void r5_emit_level_caster(R5DrawRecord draw)
{
    uint streamIndex;
    if ((draw.surface & XRAY_R5_SURFACE_CUTOUT) != 0u)
    {
        InterlockedAdd(levelAlphaDrawCount[0], 1u, streamIndex);
        if (streamIndex >= XRAY_R5_MAX_DRAWS)
            return;
        levelAlphaDraws[streamIndex] = draw;
        levelAlphaIndirectDraws[streamIndex] = r5_indexed_command(draw, streamIndex);
    }
    else
    {
        InterlockedAdd(levelOpaqueDrawCount[0], 1u, streamIndex);
        if (streamIndex >= XRAY_R5_MAX_DRAWS)
            return;
        levelOpaqueDraws[streamIndex] = draw;
        levelOpaqueIndirectDraws[streamIndex] = r5_indexed_command(draw, streamIndex);
    }
}

// Emits a draw once for each local shadow map that it can cast into.
[numthreads(64, 1, 1)]
void cs_cull_local(uint3 dispatchThread : SV_DispatchThreadID)
{
    uint drawIndex = dispatchThread.x;
    if (drawIndex >= cullConstants.drawCount)
        return;
    R5DrawRecord draw = sourceDraws[drawIndex];
    if (r5_only_for_lamps(draw))
        draw.flags &= ~XRAY_R5_DRAW_CAMERA_ONLY;
    // The picture of a distant tree turns with the camera. Its real parts cast the shadow.
    if (!r5_casts_light_shadow(draw) || r5_draw_family(draw) == XRAY_R5_FAMILY_LOD)
        return;
    draw.indexCount = r5_caster_index_count(draw);
    R5InstanceRecord instance = instances[r5_draw_instance(draw)];
    uint flags = draw.flags;
    bool level = r5_never_moves(draw);
    uint shadowCount = frameData[0].rendererSettings1.w;
    [loop]
    for (uint shadow = 0u; shadow < shadowCount; ++shadow)
    {
        R5LocalShadowRecord view = localShadows[shadow];
        if (view.axisAndTexel.w <= 0.0)
            continue;
        if (level ? !r5_draws_level_shadow(view.redraw) :
                !r5_draws_shadow_view(shadowViews[view.stateIndex]))
            continue;
        float4 sphere = instance.boundingSphere;
        // Mirrors r5_sphere_visible of the CPU.
        float4x4 readProjection = view.viewProjection;
        readProjection[0] /= view.readShare;
        readProjection[1] /= view.readShare;
        // The corners of a view reach beyond the range of the lamp. What lies there darkens
        // nothing that it lights. The filter reads a few texels beside a pixel.
        float4 clip = mul(view.viewProjection, float4(sphere.xyz, 1.0));
        float3 fromLamp = float3(clip.xy / float2(length(view.viewProjection[0].xyz),
            length(view.viewProjection[1].xyz)), clip.w);
        float range = view.farDistance * (1.0 + 4.0 * view.axisAndTexel.w);
        if ((sphere.w >= 0.0 && length(fromLamp) > range + sphere.w + 0.01) ||
            !r5_sphere_visible(readProjection, sphere))
            continue;
        draw.flags = flags | (shadow << XRAY_R5_DRAW_SHADOW_SHIFT);
        if (level)
            r5_emit_level_caster(draw);
        else
            r5_emit_caster(draw, 0.0);
    }
}
#endif
