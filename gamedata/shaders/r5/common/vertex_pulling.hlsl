#ifndef XRAY_R5_VERTEX_PULLING_HLSL
#define XRAY_R5_VERTEX_PULLING_HLSL

#include "common/abi_types.hlsl"

uint r5_pull_index(ByteAddressBuffer indexData, R5GeometryRecord geometry,
    R5DrawRecord draw, uint indirectVertex)
{
    uint localIndex = indirectVertex - draw.vertexOffset;
    return indexData.Load(geometry.indexOffsetBytes +
        (draw.firstIndex + localIndex) * 4u);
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
    return normalize(asfloat(vertexData.Load3(
        r5_vertex_address(geometry, vertexIndex, geometry.normalOffsetBytes))));
}

float2 r5_pull_uv0(ByteAddressBuffer vertexData, R5GeometryRecord geometry,
    uint vertexIndex)
{
    return asfloat(vertexData.Load2(
        r5_vertex_address(geometry, vertexIndex, geometry.uv0OffsetBytes)));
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
