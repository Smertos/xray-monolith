#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_drops StructuredBuffer<R5RainDropRecord> drops;
XRAY_R5_BINDING_streakCommands RWStructuredBuffer<R5IndirectDraw> streakCommands;
XRAY_R5_BINDING_visibleDropIndices RWStructuredBuffer<uint> visibleDropIndices;

static const uint R5_RAIN_DROP_COUNT = 2500u;

bool r5_rain_segment_visible(float4 head, float4 tail)
{
    if (head.w <= 0.0 && tail.w <= 0.0)
        return false;
    if (head.x < -head.w && tail.x < -tail.w)
        return false;
    if (head.x > head.w && tail.x > tail.w)
        return false;
    if (head.y < -head.w && tail.y < -tail.w)
        return false;
    if (head.y > head.w && tail.y > tail.w)
        return false;
    if (head.z < 0.0 && tail.z < 0.0)
        return false;
    if (head.z > head.w && tail.z > tail.w)
        return false;
    return true;
}

[numthreads(64, 1, 1)]
void cs_rain_streak_cull(uint3 dispatchThread : SV_DispatchThreadID)
{
    uint index = dispatchThread.x;
    if (index >= R5_RAIN_DROP_COUNT)
        return;
    R5FrameData frame = frameData[0];
    if (frame.rainColorAndDensity.a <= 0.0001 ||
        frame.rainSimulation.y == 0u)
    {
        return;
    }
    R5RainDropRecord drop = drops[index];
    if (drop.directionAndState.w <= 0.0 ||
        drop.positionAndLifetime.w <= 0.0)
    {
        return;
    }
    float visual = saturate(frame.rainColorAndDensity.a) * 0.5 + 0.5;
    float3 headPosition = drop.positionAndLifetime.xyz;
    float3 tailPosition = headPosition -
        normalize(drop.directionAndState.xyz) * (5.0 * visual);
    float4 headClip = mul(frame.viewProjection, float4(headPosition, 1.0));
    float4 tailClip = mul(frame.viewProjection, float4(tailPosition, 1.0));
    if (!r5_rain_segment_visible(headClip, tailClip))
        return;
    uint visibleIndex;
    InterlockedAdd(streakCommands[0].instanceCount, 1u, visibleIndex);
    if (visibleIndex < R5_RAIN_DROP_COUNT)
        visibleDropIndices[visibleIndex] = index;
}
