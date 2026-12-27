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
#ifdef XRAY_R5_BINDING_effectDraws
XRAY_R5_BINDING_effectDraws RWStructuredBuffer<R5DrawRecord> effectDraws;
XRAY_R5_BINDING_effectIndirectDraws RWStructuredBuffer<R5IndirectDraw> effectIndirectDraws;
XRAY_R5_BINDING_effectDrawCount RWStructuredBuffer<uint> effectDrawCount;
#endif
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

XRAY_R5_PUSH_CONSTANT struct R5CullConstants
{
    uint drawCount;
    uint viewIndex;
} cullConstants;

[numthreads(64, 1, 1)]
void cs_cull(uint3 dispatchThread : SV_DispatchThreadID)
{
    uint drawIndex = dispatchThread.x;
    if (drawIndex >= cullConstants.drawCount)
        return;

    R5DrawRecord draw = sourceDraws[drawIndex];
    if (cullConstants.viewIndex >= 1u)
    {
        bool staticBlocker =
            (draw.flags & XRAY_R5_DRAW_DOMAIN_MASK) ==
                XRAY_R5_DRAW_DOMAIN_WORLD &&
            (draw.flags & XRAY_R5_DRAW_DYNAMIC_GEOMETRY) == 0u &&
            (draw.familyIndex == XRAY_R5_FAMILY_RIGID_OPAQUE ||
                draw.familyIndex == XRAY_R5_FAMILY_RIGID_ALPHA_TEST ||
                draw.familyIndex == XRAY_R5_FAMILY_TREE ||
                draw.familyIndex == XRAY_R5_FAMILY_TERRAIN ||
                draw.familyIndex == XRAY_R5_FAMILY_LOD);
        bool sunCaster =
            (draw.flags & XRAY_R5_DRAW_DOMAIN_MASK) ==
                XRAY_R5_DRAW_DOMAIN_WORLD &&
            (draw.familyIndex == XRAY_R5_FAMILY_RIGID_OPAQUE ||
                draw.familyIndex == XRAY_R5_FAMILY_RIGID_ALPHA_TEST ||
                draw.familyIndex == XRAY_R5_FAMILY_SKINNED_OPAQUE ||
                draw.familyIndex == XRAY_R5_FAMILY_SKINNED_ALPHA_TEST ||
                draw.familyIndex == XRAY_R5_FAMILY_TREE ||
                draw.familyIndex == XRAY_R5_FAMILY_TERRAIN ||
                draw.familyIndex == XRAY_R5_FAMILY_LOD ||
                (draw.familyIndex == XRAY_R5_FAMILY_DETAIL &&
                    cullConstants.viewIndex == 2u));
        if ((cullConstants.viewIndex == 1u && !staticBlocker) ||
            (cullConstants.viewIndex >= 2u && !sunCaster))
            return;
    }
    R5InstanceRecord instance = instances[draw.instanceIndex];
    float4 sphere = instance.boundingSphere;
    float4x4 viewProjection = r5_draw_view_projection(frameData[0], draw.flags);
    if (cullConstants.viewIndex == 1u)
        viewProjection = frameData[0].rainViewProjection;
#ifdef XRAY_R5_BINDING_sunShadowData
    else if (cullConstants.viewIndex == 2u)
        viewProjection = sunShadowData[0].viewProjection0;
    else if (cullConstants.viewIndex == 3u)
        viewProjection = sunShadowData[0].viewProjection1;
    else if (cullConstants.viewIndex == 4u)
        viewProjection = sunShadowData[0].viewProjection2;
#endif
    float4 clipCenter = mul(viewProjection,
        float4(sphere.xyz, 1.0));
    float4 clipExtent =
        abs(mul(viewProjection, float4(sphere.w, 0.0, 0.0, 0.0))) +
        abs(mul(viewProjection, float4(0.0, sphere.w, 0.0, 0.0))) +
        abs(mul(viewProjection, float4(0.0, 0.0, sphere.w, 0.0)));
    float3 homogeneousExtent = clipExtent.xyz + clipExtent.www;
    bool visible = sphere.w < 0.0 ||
        (clipCenter.w + clipExtent.w > 0.0 &&
            all(abs(clipCenter.xyz) <=
                clipCenter.www + homogeneousExtent));
    if (!visible)
        return;

    R5IndirectDraw command;
    command.vertexCount = draw.indexCount;
    command.instanceCount = 1u;
    // The graphics shader pulls indices itself, so SV_VertexID is the local
    // index-command ordinal. firstInstance carries the compacted draw index to
    // SV_InstanceID; the signed base vertex is resolved after pulling.
    command.firstVertex = 0u;
#ifdef XRAY_R5_BINDING_opaqueDraws
    // The draw family describes geometry, not coverage. Only the material knows
    // whether the opaque stream, which has no fragment stage, may draw it.
    uint materialIndex = draw.materialIndex == XRAY_R5_INVALID_INDEX ?
        instance.materialIndex : draw.materialIndex;
    bool alphaTested = materials[materialIndex].alphaMode != 0u;
    uint streamIndex;
    if (alphaTested)
    {
        InterlockedAdd(alphaDrawCount[0], 1u, streamIndex);
        alphaDraws[streamIndex] = draw;
        command.firstInstance = streamIndex;
        alphaIndirectDraws[streamIndex] = command;
    }
    else
    {
        InterlockedAdd(opaqueDrawCount[0], 1u, streamIndex);
        opaqueDraws[streamIndex] = draw;
        command.firstInstance = streamIndex;
        opaqueIndirectDraws[streamIndex] = command;
    }
#else
    uint visibleIndex;
#ifdef XRAY_R5_BINDING_effectDraws
    if (draw.familyIndex == XRAY_R5_FAMILY_PARTICLE)
    {
        InterlockedAdd(effectDrawCount[0], 1u, visibleIndex);
        effectDraws[visibleIndex] = draw;
        command.firstInstance = visibleIndex;
        effectIndirectDraws[visibleIndex] = command;
        return;
    }
#endif
    InterlockedAdd(visibleDrawCount[0], 1u, visibleIndex);
    visibleDraws[visibleIndex] = draw;
    command.firstInstance = visibleIndex;
    indirectDraws[visibleIndex] = command;
#endif
}
