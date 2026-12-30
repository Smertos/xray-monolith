#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_state RWStructuredBuffer<R5ExposureState> state;
XRAY_R5_BINDING_tiles RWStructuredBuffer<R5LuminanceTile> tiles;

// The end of R4 bloom_luminance_3.ps, run at the start of the next frame. R4
// shades with the older of its two luminance targets, because the pass that
// follows overwrites that one. The applied scale is therefore one step behind
// the latest.
[numthreads(1, 1, 1)]
void cs_exposure(uint3 thread : SV_DispatchThreadID)
{
    if (thread.x != 0u)
        return;
    R5ExposureState exposure = state[0];
    if (exposure.started == 0u)
    {
        // r4_rendertarget.cpp clears both targets to this value.
        exposure.applied = 127.0 / 255.0;
        exposure.latest = 127.0 / 255.0;
        exposure.started = 1u;
        state[0] = exposure;
        return;
    }
    // Unrolled, so that a driver can join 16 reads. This one thread waits for each of
    // them, and the GPU has nothing else to do yet.
    float luminance = 0.0;
    for (uint first = 0u; first != 1024u; first += 16u)
    {
        [unroll]
        for (uint index = 0u; index != 16u; ++index)
            luminance += tiles[first + index].luminance;
    }
    if (tiles[0].luminance >= 0.0)
    {
        luminance /= 1024.0;
        // x: numerator, y: luminance factor, z: offset, w: easing.
        float4 middleGray = frameData[0].displayParameters;
        float scale = middleGray.x /
            (luminance * middleGray.y + middleGray.z);
        exposure.applied = exposure.latest;
        exposure.latest = lerp(exposure.latest, scale, middleGray.w);
        state[0] = exposure;
    }
}
