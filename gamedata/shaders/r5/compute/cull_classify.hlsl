#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
#ifdef XRAY_R5_BINDING_sunShadowData
XRAY_R5_BINDING_sunShadowData StructuredBuffer<R5SunShadowData> sunShadowData;
#endif
XRAY_R5_BINDING_instances StructuredBuffer<R5InstanceRecord> instances;
XRAY_R5_BINDING_sourceDraws StructuredBuffer<R5DrawRecord> sourceDraws;
#ifdef XRAY_R5_BINDING_visibleDraws
XRAY_R5_BINDING_visibleDraws RWStructuredBuffer<R5DrawRecord> visibleDraws;
XRAY_R5_BINDING_indirectDraws RWStructuredBuffer<R5IndirectDraw> indirectDraws;
XRAY_R5_BINDING_visibleDrawCount RWStructuredBuffer<uint> visibleDrawCount;
#endif
#ifdef XRAY_R5_BINDING_opaqueDraws
XRAY_R5_BINDING_materials StructuredBuffer<R5MaterialRecord> materials;
XRAY_R5_BINDING_opaqueDraws RWStructuredBuffer<R5DrawRecord> opaqueDraws;
XRAY_R5_BINDING_opaqueIndirectDraws RWStructuredBuffer<R5IndirectDraw> opaqueIndirectDraws;
XRAY_R5_BINDING_opaqueDrawCount RWStructuredBuffer<uint> opaqueDrawCount;
XRAY_R5_BINDING_alphaDraws RWStructuredBuffer<R5DrawRecord> alphaDraws;
XRAY_R5_BINDING_alphaIndirectDraws RWStructuredBuffer<R5IndirectDraw> alphaIndirectDraws;
XRAY_R5_BINDING_alphaDrawCount RWStructuredBuffer<uint> alphaDrawCount;
#endif

#ifdef XRAY_R5_BINDING_localShadows
XRAY_R5_BINDING_localShadows StructuredBuffer<R5LocalShadowRecord> localShadows;
XRAY_R5_BINDING_shadowViews StructuredBuffer<R5ShadowViewState> shadowViews;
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
void r5_emit_caster(R5DrawRecord draw, uint materialIndex)
{
    R5IndirectDraw command;
    command.vertexCount = draw.indexCount;
    command.instanceCount = 1u;
    command.firstVertex = 0u;
    // The draw family describes geometry, not coverage. Only the material knows
    // whether the opaque stream, which has no fragment stage, may draw it.
    uint streamIndex;
    if (materials[materialIndex].alphaMode != 0u)
    {
        InterlockedAdd(alphaDrawCount[0], 1u, streamIndex);
        if (streamIndex >= XRAY_R5_MAX_DRAWS)
            return;
        alphaDraws[streamIndex] = draw;
        command.firstInstance = streamIndex;
        alphaIndirectDraws[streamIndex] = command;
    }
    else
    {
        InterlockedAdd(opaqueDrawCount[0], 1u, streamIndex);
        if (streamIndex >= XRAY_R5_MAX_DRAWS)
            return;
        opaqueDraws[streamIndex] = draw;
        command.firstInstance = streamIndex;
        opaqueIndirectDraws[streamIndex] = command;
    }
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
            // Without a sun there is nothing to draw.
            if ((sunShadowData[0].settings.x & cascade) == 0u)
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

#ifdef XRAY_R5_BINDING_opaqueDraws
    r5_emit_caster(draw, draw.materialIndex == XRAY_R5_INVALID_INDEX ?
        instance.materialIndex : draw.materialIndex);
#else
    R5IndirectDraw command;
    command.vertexCount = draw.indexCount;
    command.instanceCount = 1u;
    // The graphics shader pulls indices itself, so SV_VertexID is the local
    // index-command ordinal. firstInstance carries the compacted draw index to
    // SV_InstanceID; the signed base vertex is resolved after pulling.
    command.firstVertex = 0u;
    uint visibleIndex;
    InterlockedAdd(visibleDrawCount[0], 1u, visibleIndex);
    visibleDraws[visibleIndex] = draw;
    command.firstInstance = visibleIndex;
    indirectDraws[visibleIndex] = command;
#endif
}

#ifdef XRAY_R5_BINDING_localShadows
// Emits a draw once for each local shadow map that it can cast into.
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
        // The depth of a perspective view says little about the far plane.
        float axialDistance =
            mul(view.viewProjection, float4(sphere.xyz, 1.0)).w;
        if (axialDistance - sphere.w > view.farDistance ||
            !r5_sphere_visible(view.viewProjection, sphere))
            continue;
        draw.flags = flags | (shadow << XRAY_R5_DRAW_SHADOW_SHIFT);
        r5_emit_caster(draw, materialIndex);
    }
}
#endif
