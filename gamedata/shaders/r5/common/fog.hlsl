#ifndef XRAY_R5_FOG_HLSL
#define XRAY_R5_FOG_HLSL

#include "common/abi_types.hlsl"

// Depth is cleared to exactly 1, and nothing is drawn there.
bool r5_is_sky(float depth)
{
    return depth >= 1.0;
}

// R4 combine_1 distance fog: linear from fog_near to fog_far along the view ray. Clamp
// distance * x + y.
float2 r5_fog_line(R5FrameData frame)
{
    float fogRange = frame.fogParameters.y - frame.fogParameters.x;
    return fogRange > 0.0 ? float2(1.0, -frame.fogParameters.x) / fogRange : 0.0;
}

#endif
