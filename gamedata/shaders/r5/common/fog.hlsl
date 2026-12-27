#ifndef XRAY_R5_FOG_HLSL
#define XRAY_R5_FOG_HLSL

#include "common/abi_types.hlsl"

// Depth is cleared to exactly 1, and nothing is drawn there.
bool r5_is_sky(float depth)
{
    return depth >= 1.0;
}

// R4 combine_1 distance fog: linear from fog_near to fog_far along the view ray.
// HUD pixels decode as a few millimetres away here, so they stay clear.
float r5_fog_factor(R5FrameData frame, float2 ndc, float depth)
{
    float fogNear = frame.fogParameters.x;
    float fogRange = frame.fogParameters.y - fogNear;
    if (fogRange <= 0.0)
        return 0.0;
    float viewDistance = distance(
        r5_unproject(frame.inverseViewProjection, ndc, depth),
        frame.cameraPosition.xyz);
    return saturate((viewDistance - fogNear) / fogRange);
}

#endif
