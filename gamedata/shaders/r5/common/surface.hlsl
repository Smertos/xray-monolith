#ifndef XRAY_R5_SURFACE_HLSL
#define XRAY_R5_SURFACE_HLSL

struct R5SurfaceData
{
    float3 albedo;
    float3 worldNormal;
    // Normal without the bump map. The shadow map holds the geometry, so the
    // shadow bias must not follow the bumps.
    float3 receiverNormal;
    float gloss;
    float hemi;
    float materialCoordinate;
    // Constant that replaces the accumulated sun light; see emissiveLight.
    float emissiveLight;
};

// The G-buffer albedo alpha carries the draw domain, because HUD pixels need a
// different projection to recover their world position.
float r5_encode_draw_domain(uint domain)
{
    return float(domain) * 0.5;
}

uint r5_decode_draw_domain(float encoded)
{
    return uint(encoded * 2.0 + 0.5);
}

// The G-buffer holds signed 16-bit floats, so -1..1 keeps the most precision.
float2 r5_encode_normal_octahedron(float3 normal)
{
    normal /= abs(normal.x) + abs(normal.y) + abs(normal.z);
    float2 encoded = normal.xy;
    if (normal.z < 0.0)
        encoded = (1.0 - abs(encoded.yx)) * (encoded.xy >= 0.0 ? 1.0 : -1.0);
    return encoded;
}

float3 r5_decode_normal_octahedron(float2 octahedron)
{
    float3 normal = float3(octahedron, 1.0 - abs(octahedron.x) - abs(octahedron.y));
    if (normal.z < 0.0)
        normal.xy = (1.0 - abs(normal.yx)) * (normal.xy >= 0.0 ? 1.0 : -1.0);
    return normalize(normal);
}

#endif
