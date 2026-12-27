#ifndef XRAY_R5_TONEMAP_HLSL
#define XRAY_R5_TONEMAP_HLSL

// R4 multiplies by the adapted luminance scale first. With r2_tonemap off that
// scale is exactly 1; R5 has no luminance pass yet and always uses that value.
static const float XRAY_R5_TONEMAP_SCALE = 1.0;

// tonemap() of R4 common_functions.h. R4 writes it to an 8-bit target, so the
// result clamps before anything blends over it.
float3 r5_tonemap(float3 color)
{
    color = max(color, 0.0) * XRAY_R5_TONEMAP_SCALE;
    const float whiteSquared = 1.7 * 1.7;
    return saturate(color * (1.0 + color / whiteSquared) / (color + 1.0));
}

#endif
