#ifndef XRAY_R5_MATERIAL_HLSL
#define XRAY_R5_MATERIAL_HLSL

// Diffuse channel of R4's s_material volume: one falloff curve per slice
// (Oren-Nayar, Blinn, Phong, metal), 128 texels wide, filtered linearly. The
// material axis wraps, so coordinate 0 blends the last slice with the first.
float r5_material_diffuse(float cosine, float materialCoordinate)
{
    float x = saturate((saturate(cosine) * 128.0 - 0.5) / 127.0);
    float4 curves = float4(pow(x, 0.75), pow(x, 0.90), x, x);
    float slice = materialCoordinate * 4.0 - 0.5;
    float lower = floor(slice);
    return lerp(curves[uint(lower + 4.0) % 4u],
        curves[uint(lower + 5.0) % 4u], slice - lower);
}

#endif
