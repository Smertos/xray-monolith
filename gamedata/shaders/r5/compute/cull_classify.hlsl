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
#ifdef XRAY_R5_BINDING_materials
XRAY_R5_BINDING_materials StructuredBuffer<R5MaterialRecord> materials;
#endif
#ifdef XRAY_R5_BINDING_nearLeafIndirectDraws
XRAY_R5_BINDING_nearLeafIndirectDraws RWStructuredBuffer<R5IndexedIndirectDraw> nearLeafIndirectDraws;
XRAY_R5_BINDING_nearLeafDrawCount RWStructuredBuffer<uint> nearLeafDrawCount;
XRAY_R5_BINDING_farLeafIndirectDraws RWStructuredBuffer<R5IndexedIndirectDraw> farLeafIndirectDraws;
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
XRAY_R5_BINDING_shadowParts StructuredBuffer<R5ShadowPart> shadowParts;
XRAY_R5_BINDING_boxes StructuredBuffer<R5DrawBox> boxes;
#endif

XRAY_R5_PUSH_CONSTANT struct R5CullConstants
{
    uint drawCount;
    uint viewIndex;
} cullConstants;

// Grass casts only where the caller allows it.
bool r5_casts_light_shadow(R5DrawRecord draw)
{
    return (draw.flags & (XRAY_R5_DRAW_DOMAIN_MASK |
            XRAY_R5_DRAW_CAMERA_ONLY)) == XRAY_R5_DRAW_DOMAIN_WORLD &&
        (draw.familyIndex == XRAY_R5_FAMILY_RIGID_OPAQUE ||
            draw.familyIndex == XRAY_R5_FAMILY_RIGID_ALPHA_TEST ||
            draw.familyIndex == XRAY_R5_FAMILY_SKINNED_OPAQUE ||
            draw.familyIndex == XRAY_R5_FAMILY_SKINNED_ALPHA_TEST ||
            draw.familyIndex == XRAY_R5_FAMILY_TREE ||
            draw.familyIndex == XRAY_R5_FAMILY_TERRAIN ||
            draw.familyIndex == XRAY_R5_FAMILY_LOD);
}

bool r5_sphere_visible(float4x4 viewProjection, float4 sphere)
{
    float4 clipCenter = mul(viewProjection,
        float4(sphere.xyz, 1.0));
    float4 clipExtent =
        abs(mul(viewProjection, float4(sphere.w, 0.0, 0.0, 0.0))) +
        abs(mul(viewProjection, float4(0.0, sphere.w, 0.0, 0.0))) +
        abs(mul(viewProjection, float4(0.0, 0.0, sphere.w, 0.0)));
    float3 homogeneousExtent = clipExtent.xyz + clipExtent.www;
    return sphere.w < 0.0 ||
        (clipCenter.w + clipExtent.w > 0.0 &&
            all(abs(clipCenter.xyz) <=
                clipCenter.www + homogeneousExtent));
}

#ifdef XRAY_R5_BINDING_opaqueDraws
// "depth" is that of the nearest point to the sun.
void r5_emit_caster(R5DrawRecord draw, uint materialIndex, float depth)
{
    // The draw family describes geometry, not coverage. Only the material knows
    // whether the opaque stream, which has no fragment stage, may draw it.
    uint streamIndex;
    if (materials[materialIndex].alphaMode != 0u)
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
bool r5_near_leaf(R5DrawRecord draw, R5MaterialRecord material, float4 sphere)
{
    return (draw.flags & XRAY_R5_DRAW_DOMAIN_MASK) == XRAY_R5_DRAW_DOMAIN_WORLD &&
        draw.familyIndex != XRAY_R5_FAMILY_LOD && material.parallaxHeight == 0.0 &&
        sphere.w >= 0.0 &&
        distance(frameData[0].cameraPosition.xyz, sphere.xyz) - sphere.w < NearLeafDistance;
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

[numthreads(64, 1, 1)]
void cs_cull(uint3 dispatchThread : SV_DispatchThreadID)
{
    uint drawIndex = dispatchThread.x;
    if (drawIndex >= cullConstants.drawCount)
        return;

    // The two views of what stops the rain.
    bool rainView = cullConstants.viewIndex == 1u || cullConstants.viewIndex == 5u;
    if (rainView && frameData[0].rainColorAndDensity.a <= 0.0001)
        return;
    if (cullConstants.viewIndex == 5u && frameData[0].wetSurfaces.x <= 0.0)
        return;

    R5DrawRecord draw = sourceDraws[drawIndex];
    if (cullConstants.viewIndex == 0u &&
        (draw.flags & XRAY_R5_DRAW_SHADOW_ONLY) != 0u)
        return;
    if (cullConstants.viewIndex >= 1u)
    {
        bool staticBlocker =
            (draw.flags & XRAY_R5_DRAW_DOMAIN_MASK) ==
                XRAY_R5_DRAW_DOMAIN_WORLD &&
            (draw.flags & XRAY_R5_DRAW_LEVEL) != 0u &&
            (draw.flags & XRAY_R5_DRAW_DYNAMIC_GEOMETRY) == 0u &&
            (draw.familyIndex == XRAY_R5_FAMILY_RIGID_OPAQUE ||
                draw.familyIndex == XRAY_R5_FAMILY_RIGID_ALPHA_TEST ||
                draw.familyIndex == XRAY_R5_FAMILY_TREE ||
                draw.familyIndex == XRAY_R5_FAMILY_TERRAIN ||
                draw.familyIndex == XRAY_R5_FAMILY_LOD);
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
            (draw.familyIndex == XRAY_R5_FAMILY_DETAIL && grassShadow);
        if (rainView ? !staticBlocker : !sunCaster)
            return;
    }
    R5InstanceRecord instance = instances[draw.instanceIndex];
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
    if (!r5_sphere_visible(viewProjection, sphere))
        return;
#ifdef XRAY_R5_BINDING_sunShadowData
    if (!rainView)
    {
        // The spheres of trees and grass belong to their rest position; see r5_rigid_vertex.
        bool tree = draw.familyIndex == XRAY_R5_FAMILY_TREE &&
            (draw.flags & XRAY_R5_DRAW_TREE_STATIC) == 0u;
        if (sphere.w >= 0.0 && (tree || draw.familyIndex == XRAY_R5_FAMILY_DETAIL))
        {
            float2 wind = tree ? frameData[0].windDirectionAndStrength.xz :
                instance.vegetationColorScale.xz;
            sphere.w += length(wind) * (abs(sphere.y - instance.worldRow1.w) + sphere.w);
        }
        if (!r5_reaches_sun_view(viewProjection, sphere,
                r5_sun_view(sunViews, cullConstants.viewIndex - 2u)))
            return;
    }
#endif

#ifdef XRAY_R5_BINDING_opaqueDraws
    r5_emit_caster(draw, draw.materialIndex == XRAY_R5_INVALID_INDEX ?
        instance.materialIndex : draw.materialIndex, sphere.w < 0.0 ? 0.0 :
        mul(viewProjection, float4(sphere.xyz, 1.0)).z -
            sphere.w * length(viewProjection[2].xyz));
#else
    uint streamIndex;
#ifdef XRAY_R5_BINDING_nearLeafIndirectDraws
    // The camera has three streams, which all refer to the draws of the scene.
    R5IndexedIndirectDraw command = r5_indexed_command(draw, drawIndex);
    R5MaterialRecord material = materials[draw.materialIndex == XRAY_R5_INVALID_INDEX ?
        instance.materialIndex : draw.materialIndex];
    if (material.alphaMode == 0u)
    {
        InterlockedAdd(visibleDrawCount[0], 1u, streamIndex);
        indirectDraws[streamIndex] = command;
    }
    else if (r5_near_leaf(draw, material, sphere))
    {
        InterlockedAdd(nearLeafDrawCount[0], 1u, streamIndex);
        nearLeafIndirectDraws[streamIndex] = command;
    }
    else
    {
        InterlockedAdd(farLeafDrawCount[0], 1u, streamIndex);
        farLeafIndirectDraws[streamIndex] = command;
    }
#else
    InterlockedAdd(visibleDrawCount[0], 1u, streamIndex);
    visibleDraws[streamIndex] = draw;
    indirectDraws[streamIndex] = r5_indexed_command(draw, streamIndex);
#endif
#endif
}

#ifdef XRAY_R5_BINDING_localShadows
// Emits a draw once for each local shadow map that it can cast into.
// Of a view, the part that a caster must touch: left, bottom, right and top of the
// rectangle, from -1 to 1, and the distance of the farthest pixel along the axis.
void r5_wanted_part(R5LocalShadowRecord view, out float4 sides, out float farthest)
{
    sides = float4(-1.0, -1.0, 1.0, 1.0);
    farthest = view.farDistance;
    R5ShadowPart part = shadowParts[view.stateIndex];
    if ((shadowViews[view.stateIndex].outdated & XRAY_R5_SHADOW_IN_PART) == 0u ||
        part.farthest == 0x7fffffff)
        return;
    // The lights read the map up to six texels beside the place of a pixel: the filter
    // reaches two and the offset against self-shadowing three; see r5_local_shadow.
    float margin = 12.0 / float(view.tileTexels.z - view.tileTexels.x + 1u);
    float4 edges = float4(part.edges) / XRAY_R5_SHADOW_PART_SCALE - margin;
    sides = clamp(float4(edges.xy, -edges.zw), -1.0, 1.0);
    float reach = float(-part.farthest) / 1024.0;
    farthest = min(farthest, reach * (1.0 + 6.0 * view.axisAndTexel.w) + 0.01);
}

// Whether a box or, with an extent of 0, a sphere touches the part.
bool r5_touches_part(float4x4 viewProjection, float3 center, float3 extent, float radius,
    float4 sides, float farthest)
{
    float4 planes[5] = {viewProjection[0] - sides.x * viewProjection[3],
        viewProjection[1] - sides.y * viewProjection[3],
        sides.z * viewProjection[3] - viewProjection[0],
        sides.w * viewProjection[3] - viewProjection[1],
        float4(0.0, 0.0, 0.0, farthest) - viewProjection[3]};
    [unroll]
    for (uint plane = 0u; plane < 5u; ++plane)
    {
        if (dot(planes[plane], float4(center, 1.0)) + dot(abs(planes[plane].xyz), extent) +
            radius * length(planes[plane].xyz) < 0.0)
            return false;
    }
    return true;
}

[numthreads(64, 1, 1)]
void cs_cull_local(uint3 dispatchThread : SV_DispatchThreadID)
{
    uint drawIndex = dispatchThread.x;
    if (drawIndex >= cullConstants.drawCount)
        return;
    R5DrawRecord draw = sourceDraws[drawIndex];
    if (!r5_casts_light_shadow(draw))
        return;
    R5InstanceRecord instance = instances[draw.instanceIndex];
    uint materialIndex = draw.materialIndex == XRAY_R5_INVALID_INDEX ?
        instance.materialIndex : draw.materialIndex;
    uint flags = draw.flags;
    R5DrawBox box = boxes[draw.instanceIndex];
    // The bounds of trees belong to their rest position; see r5_rigid_vertex.
    float sway = 0.0;
    if (draw.familyIndex == XRAY_R5_FAMILY_TREE && (flags & XRAY_R5_DRAW_TREE_STATIC) == 0u)
    {
        sway = length(frameData[0].windDirectionAndStrength.xz) *
            (abs(instance.boundingSphere.y - instance.worldRow1.w) +
                max(instance.boundingSphere.w, 0.0));
    }
    uint shadowCount = frameData[0].rendererSettings1.w;
    [loop]
    for (uint shadow = 0u; shadow < shadowCount; ++shadow)
    {
        R5LocalShadowRecord view = localShadows[shadow];
        if (view.axisAndTexel.w <= 0.0)
            continue;
        if (!r5_draws_shadow_view(shadowViews[view.stateIndex]))
            continue;
        float4 sphere = instance.boundingSphere;
        if (!r5_sphere_visible(view.viewProjection, sphere))
            continue;
        // The depth of a perspective view says little about the far plane.
        float4 sides;
        float farthest;
        r5_wanted_part(view, sides, farthest);
        if (sphere.w >= 0.0 && !r5_touches_part(view.viewProjection, sphere.xyz, 0.0,
                sphere.w + sway, sides, farthest))
            continue;
        if (box.extent.x >= 0.0 && !r5_touches_part(view.viewProjection, box.center.xyz,
                box.extent.xyz + sway + 0.01, 0.0, sides, farthest))
            continue;
        draw.flags = flags | (shadow << XRAY_R5_DRAW_SHADOW_SHIFT);
        r5_emit_caster(draw, materialIndex, 0.0);
    }
}
#endif
