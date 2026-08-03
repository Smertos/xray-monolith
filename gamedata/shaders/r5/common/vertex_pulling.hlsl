#ifndef XRAY_R5_VERTEX_PULLING_HLSL
#define XRAY_R5_VERTEX_PULLING_HLSL

#include "common/abi_types.hlsl"

uint r5_pull_index(ByteAddressBuffer indexData, R5GeometryRecord geometry,
    R5DrawRecord draw, uint vertexInDraw)
{
    uint relativeIndex = indexData.Load(geometry.indexOffsetBytes +
        (draw.firstIndex + vertexInDraw) * 4u);
    // vertexOffset retains the signed VkDrawIndexed base-vertex bits. Unsigned
    // addition gives the same two's-complement result after CPU validation has
    // proved that the resolved vertex remains inside the mesh.
    return relativeIndex + draw.vertexOffset;
}

uint r5_vertex_address(R5GeometryRecord geometry, uint vertexIndex, uint attributeOffset)
{
    return attributeOffset + vertexIndex * geometry.vertexStrideBytes;
}

float3 r5_pull_position(ByteAddressBuffer vertexData, R5GeometryRecord geometry,
    uint vertexIndex)
{
    return asfloat(vertexData.Load3(
        r5_vertex_address(geometry, vertexIndex, geometry.positionOffsetBytes)));
}

float3 r5_pull_normal(ByteAddressBuffer vertexData, R5GeometryRecord geometry,
    uint vertexIndex)
{
    uint packed = vertexData.Load(
        r5_vertex_address(geometry, vertexIndex, geometry.normalOffsetBytes));
    float3 normal = float3(packed & 0xffu, (packed >> 8u) & 0xffu,
        (packed >> 16u) & 0xffu) * (2.0 / 255.0) - 1.0;
    return normalize(normal);
}

float r5_pull_hemi(ByteAddressBuffer vertexData, R5GeometryRecord geometry,
    uint vertexIndex)
{
    uint packed = vertexData.Load(
        r5_vertex_address(geometry, vertexIndex, geometry.normalOffsetBytes));
    return float((packed >> 24u) & 0xffu) * (1.0 / 255.0);
}

float2 r5_pull_uv0(ByteAddressBuffer vertexData, R5GeometryRecord geometry,
    uint vertexIndex)
{
    return asfloat(vertexData.Load2(
        r5_vertex_address(geometry, vertexIndex, geometry.uv0OffsetBytes)));
}

float r5_pull_vegetation_rigidity(ByteAddressBuffer vertexData,
    R5GeometryRecord geometry, uint vertexIndex)
{
    return asfloat(vertexData.Load(r5_vertex_address(geometry, vertexIndex,
        geometry.vegetationOffsetBytes)));
}

float2 r5_pull_lod_uv1(ByteAddressBuffer vertexData,
    R5GeometryRecord geometry, uint vertexIndex)
{
    return asfloat(vertexData.Load2(r5_vertex_address(geometry, vertexIndex,
        geometry.positionOffsetBytes + 28u)));
}

float3 r5_pull_lod_parameters(ByteAddressBuffer vertexData,
    R5GeometryRecord geometry, uint vertexIndex)
{
    return asfloat(vertexData.Load3(r5_vertex_address(geometry, vertexIndex,
        geometry.positionOffsetBytes + 36u)));
}

uint4 r5_pull_bone_indices(ByteAddressBuffer vertexData, R5GeometryRecord geometry,
    uint vertexIndex)
{
    return vertexData.Load4(
        r5_vertex_address(geometry, vertexIndex, geometry.boneIndexOffsetBytes));
}

float4 r5_pull_bone_weights(ByteAddressBuffer vertexData, R5GeometryRecord geometry,
    uint vertexIndex)
{
    return asfloat(vertexData.Load4(
        r5_vertex_address(geometry, vertexIndex, geometry.boneWeightOffsetBytes)));
}

#endif
