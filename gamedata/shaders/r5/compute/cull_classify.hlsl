#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_instances StructuredBuffer<R5InstanceRecord> instances;
XRAY_R5_BINDING_sourceDraws StructuredBuffer<R5DrawRecord> sourceDraws;
XRAY_R5_BINDING_visibleDraws RWStructuredBuffer<R5DrawRecord> visibleDraws;
XRAY_R5_BINDING_indirectDraws RWStructuredBuffer<R5IndirectDraw> indirectDraws;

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
    R5InstanceRecord instance = instances[draw.instanceIndex];
    float3 origin = float3(instance.worldRow0.w,
        instance.worldRow1.w, instance.worldRow2.w);
    float4 clipOrigin = mul(frameData[0].viewProjection, float4(origin, 1.0));
    bool visible = clipOrigin.w > 0.0 &&
        all(abs(clipOrigin.xyz) <= clipOrigin.w * 1.1);
    if (!visible)
        return;

    // Phase 3 replaces this stable one-to-one slot with subgroup compaction
    // and an indirect-count buffer; this entry already fixes the ABI.
    visibleDraws[drawIndex] = draw;
    R5IndirectDraw command;
    command.vertexCount = draw.indexCount;
    command.instanceCount = 1u;
    command.firstVertex = draw.vertexOffset;
    command.firstInstance = drawIndex;
    indirectDraws[drawIndex] = command;
}
