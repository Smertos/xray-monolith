#ifndef XRAY_R5_TONEMAP_HLSL
#define XRAY_R5_TONEMAP_HLSL

// def_hdr of R4: the bright image that drives exposure stores color / 9.
static const float XRAY_R5_BRIGHT_RANGE = 9.0;

// tonemap() of R4 common_functions.h. scale is the applied R5ExposureState.
// R4 writes the result to an 8-bit target, so callers clamp it before blending.
float3 r5_tonemap(float3 color, float scale)
{
    color = max(color, 0.0) * scale;
    const float whiteSquared = 1.7 * 1.7;
    return color * (1.0 + color / whiteSquared) / (color + 1.0);
}

#endif
