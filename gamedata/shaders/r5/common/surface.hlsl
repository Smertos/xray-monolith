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

// The G-buffer has three images of four bytes for each pixel:
// albedo:   the color, and the gloss in alpha. R4 has 8 bits for each as well.
// normal:   the octahedral coordinates of the normal, as 16-bit floats like R4.
// material: 8 bits for each coordinate of the normal without the bump map, which is exact
//           to one degree. Blue is the sky light. Alpha has 5 bits for the material, as
//           R4, and 2 for the light.
struct R5PackedSurface
{
    float4 albedo;
    float2 normal;
    float4 material;
};

static const float R5_MATERIAL_STEPS = 31.0 / 1.333333333;

// The light has the four values of r4_emissive_light.
uint r5_pack_emissive(float light)
{
    return light < 0.0 ? 3u : (light > 1.0 ? 2u : (light > 0.0 ? 1u : 0u));
}

float r5_pack_material(float materialCoordinate, float emissiveLight)
{
    return float(uint(materialCoordinate * R5_MATERIAL_STEPS + 0.5) |
        r5_pack_emissive(emissiveLight) << 5u) / 255.0;
}

R5PackedSurface r5_pack_surface(R5SurfaceData surface)
{
    R5PackedSurface packed;
    packed.albedo = float4(surface.albedo, surface.gloss);
    packed.normal = r5_encode_normal_octahedron(surface.worldNormal);
    // 127 of 255 is exactly 0.
    packed.material.rg =
        (r5_encode_normal_octahedron(surface.receiverNormal) * 127.0 + 127.0) / 255.0;
    packed.material.b = surface.hemi;
    packed.material.a = r5_pack_material(surface.materialCoordinate, surface.emissiveLight);
    return packed;
}

// The normal without the bump map in 16 bits, for code that must keep it for long.
uint r5_receiver_bits(float4 material)
{
    uint2 stored = uint2(material.rg * 255.0 + 0.5);
    return stored.x | stored.y << 8u;
}

float3 r5_receiver_normal(uint bits)
{
    return r5_decode_normal_octahedron(
        (float2(uint2(bits, bits >> 8u) & 255u) - 127.0) / 127.0);
}

float r5_material_coordinate(float4 material)
{
    return float(uint(material.a * 255.0 + 0.5) & 31u) / R5_MATERIAL_STEPS;
}

float r5_emissive_light(float4 material)
{
    uint light = uint(material.a * 255.0 + 0.5) >> 5u;
    return light == 3u ? -1.0 : (light == 2u ? 16.0 : float(light));
}

#endif
