#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_streakCommands RWStructuredBuffer<R5IndirectDraw> streakCommands;
XRAY_R5_BINDING_streakCount RWStructuredBuffer<uint> streakCount;

[numthreads(64, 1, 1)]
void cs_rain_streak_prepare(uint3 dispatchThread : SV_DispatchThreadID)
{
    if (dispatchThread.x != 0u)
        return;
    bool rainActive = frameData[0].rainColorAndDensity.a > 0.0001 &&
        frameData[0].rainSimulation.y != 0u;
    R5IndirectDraw command;
    command.vertexCount = 6u;
    command.instanceCount = 0u;
    command.firstVertex = 0u;
    command.firstInstance = 0u;
    streakCommands[0] = command;
    streakCount[0] = rainActive ? 1u : 0u;
}
