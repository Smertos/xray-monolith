#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_splashes RWStructuredBuffer<R5RainSplashRecord> splashes;

static const uint R5_RAIN_SPLASH_COUNT = 1000u;

[numthreads(64, 1, 1)]
void cs_rain_splash_update(uint3 dispatchThread : SV_DispatchThreadID)
{
    uint index = dispatchThread.x;
    if (index >= R5_RAIN_SPLASH_COUNT)
        return;
    R5FrameData frame = frameData[0];
    R5RainSplashRecord splash = splashes[index];
    if (frame.rainColorAndDensity.a <= 0.0001 ||
        splash.state != frame.rainSimulation.x)
    {
        splash.state = 0u;
        splashes[index] = splash;
        return;
    }
    splash.age += min(max(frame.timeAndFrame.y, 0.0), 0.05);
    if (splash.age >= splash.lifetime)
        splash.state = 0u;
    splashes[index] = splash;
}
