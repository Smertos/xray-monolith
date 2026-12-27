#ifndef XRAY_R5_MATERIAL_HLSL
#define XRAY_R5_MATERIAL_HLSL

// R4's s_material volume: x is N.L, y is N.H, and z the material (Oren-Nayar,
// Blinn, Phong, metal). Returns the diffuse and the specular response.
float2 r5_material_response(Texture3D<float4> curves, SamplerState wrapSampler,
    float cosine, float halfCosine, float materialCoordinate)
{
    // smp_material clamps x and y but wraps z, so that coordinate 0 blends the
    // last material with the first.
    const float2 halfTexel = 0.5 / float2(128.0, 256.0);
    float2 uv = clamp(float2(cosine, halfCosine), halfTexel, 1.0 - halfTexel);
    return curves.SampleLevel(
        wrapSampler, float3(uv, materialCoordinate), 0.0).xy;
}

#endif
