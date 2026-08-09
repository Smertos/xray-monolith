#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_instances StructuredBuffer<R5InstanceRecord> instances;
XRAY_R5_BINDING_sourceDraws StructuredBuffer<R5DrawRecord> sourceDraws;
XRAY_R5_BINDING_visibleDraws RWStructuredBuffer<R5DrawRecord> visibleDraws;
XRAY_R5_BINDING_indirectDraws RWStructuredBuffer<R5IndirectDraw> indirectDraws;
XRAY_R5_BINDING_visibleDrawCount RWStructuredBuffer<uint> visibleDrawCount;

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
    if (cullConstants.viewIndex == 1u)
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
        if (!staticBlocker)
            return;
    }
    R5InstanceRecord instance = instances[draw.instanceIndex];
    float4 sphere = instance.boundingSphere;
    float4x4 viewProjection = cullConstants.viewIndex == 1u ?
        frameData[0].rainViewProjection :
        r5_draw_view_projection(frameData[0], draw.flags);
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

    uint visibleIndex;
    InterlockedAdd(visibleDrawCount[0], 1u, visibleIndex);
    visibleDraws[visibleIndex] = draw;
    R5IndirectDraw command;
    command.vertexCount = draw.indexCount;
    command.instanceCount = 1u;
    // The graphics shader pulls indices itself, so SV_VertexID is the local
    // index-command ordinal. firstInstance carries the compacted draw index to
    // SV_InstanceID; the signed base vertex is resolved after pulling.
    command.firstVertex = 0u;
    command.firstInstance = visibleIndex;
    indirectDraws[visibleIndex] = command;
}
