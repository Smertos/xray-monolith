#ifndef XRAY_R5_VERTEX_PULLING_HLSL
#define XRAY_R5_VERTEX_PULLING_HLSL

#include "common/abi_types.hlsl"

// 48 bytes in three parts. A shadow map of solid things needs only the first one, and a
// tree in the wind only the first two.
struct R5VertexPlace
{
    float3 position;
    float rigidity;
};
struct R5VertexSurface
{
    float2 uv;
    // Three directions have 8 bits for each axis. The upper byte of this one is the sky
    // light, and those of the others are the blend and the opacity of a far tree. For a leaf
    // in the wind, the one of the tangent is the sky light on its back.
    uint normal;
    uint tangent;
};
struct R5VertexExtra
{
    // Of the lightmap, or of the second picture of a far tree.
    float2 uv;
    uint binormal;
    // The sky light of a far tree.
    float hemi;
};
typedef vk::BufferPointer<R5VertexPlace, 4> R5VertexPlacePointer;
typedef vk::BufferPointer<R5VertexSurface, 4> R5VertexSurfacePointer;
typedef vk::BufferPointer<R5VertexExtra, 4> R5VertexExtraPointer;

uint64_t r5_vertex_address(uint64_t first, uint index)
{
    return first + uint64_t(index * 48u);
}

R5VertexPlace r5_vertex_place(uint64_t vertex)
{
    return R5VertexPlacePointer(vertex).Get();
}

R5VertexSurface r5_vertex_surface(uint64_t vertex)
{
    return R5VertexSurfacePointer(vertex + 16u).Get();
}

R5VertexExtra r5_vertex_extra(uint64_t vertex)
{
    return R5VertexExtraPointer(vertex + 32u).Get();
}

float3 r5_unpack_direction(uint packed)
{
    return float3(packed & 0xffu, (packed >> 8u) & 0xffu,
        (packed >> 16u) & 0xffu) * (2.0 / 255.0) - 1.0;
}

float r5_upper_byte(uint packed)
{
    return float(packed >> 24u) / 255.0;
}

#endif
