#ifndef XRAY_R5_SURFACE_HLSL
#define XRAY_R5_SURFACE_HLSL

struct R5SurfaceData
{
    float3 albedo;
    float opacity;
    float3 worldNormal;
    float gloss;
    float hemi;
    float ao;
    float3 emissive;
    uint materialClass;
};

float2 r5_encode_normal_octahedron(float3 normal)
{
    normal /= abs(normal.x) + abs(normal.y) + abs(normal.z);
    float2 encoded = normal.xy;
    if (normal.z < 0.0)
        encoded = (1.0 - abs(encoded.yx)) * (encoded.xy >= 0.0 ? 1.0 : -1.0);
    return encoded * 0.5 + 0.5;
}

float3 r5_decode_normal_octahedron(float2 encoded)
{
    float2 octahedron = encoded * 2.0 - 1.0;
    float3 normal = float3(octahedron, 1.0 - abs(octahedron.x) - abs(octahedron.y));
    if (normal.z < 0.0)
        normal.xy = (1.0 - abs(normal.yx)) * (normal.xy >= 0.0 ? 1.0 : -1.0);
    return normalize(normal);
}

#endif
