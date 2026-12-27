#ifndef XRAY_R5_VERTEX_PULLING_HLSL
#define XRAY_R5_VERTEX_PULLING_HLSL

#include "common/abi_types.hlsl"

struct R5PhysicalUint { uint value; };
typedef vk::BufferPointer<R5PhysicalUint> R5PhysicalUintPointer;

uint r5_physical_uint(uint64_t address)
{
    return R5PhysicalUintPointer(address).Get().value;
}

uint2 r5_physical_uint2(uint64_t address)
{
    return uint2(r5_physical_uint(address),
        r5_physical_uint(address + 4u));
}

uint3 r5_physical_uint3(uint64_t address)
{
    return uint3(r5_physical_uint(address),
        r5_physical_uint(address + 4u),
        r5_physical_uint(address + 8u));
}

uint4 r5_physical_uint4(uint64_t address)
{
    return uint4(r5_physical_uint(address),
        r5_physical_uint(address + 4u),
        r5_physical_uint(address + 8u),
        r5_physical_uint(address + 12u));
}

// The upper byte holds something else.
float3 r5_unpack_direction(uint packed)
{
    return float3(packed & 0xffu, (packed >> 8u) & 0xffu,
        (packed >> 16u) & 0xffu) * (2.0 / 255.0) - 1.0;
}

// Facet blend, opacity, hemisphere.
float3 r5_unpack_lod_parameters(uint3 packed)
{
    return float3(float(packed.x >> 24u) / 255.0,
        float(packed.y >> 24u) / 255.0, asfloat(packed.z));
}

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

uint r5_pull_physical_index(R5GeometryRecord geometry,
    R5DrawRecord draw, uint vertexInDraw)
{
    uint relativeIndex = r5_physical_uint(geometry.indexAddress +
        uint64_t(draw.firstIndex + vertexInDraw) * 4u);
    return relativeIndex + draw.vertexOffset;
}

uint r5_vertex_address(R5GeometryRecord geometry, uint vertexIndex, uint attributeOffset)
{
    return attributeOffset + vertexIndex * geometry.vertexStrideBytes;
}

uint64_t r5_physical_vertex_address(R5GeometryRecord geometry,
    uint vertexIndex, uint attributeOffset)
{
    return geometry.vertexAddress + uint64_t(attributeOffset) +
        uint64_t(vertexIndex) * uint64_t(geometry.vertexStrideBytes);
}

float3 r5_pull_physical_position(R5GeometryRecord geometry, uint vertexIndex)
{
    return asfloat(r5_physical_uint3(r5_physical_vertex_address(
        geometry, vertexIndex, geometry.positionOffsetBytes)));
}

float3 r5_pull_physical_normal(R5GeometryRecord geometry, uint vertexIndex)
{
    uint packed = r5_physical_uint(r5_physical_vertex_address(
        geometry, vertexIndex, geometry.normalOffsetBytes));
    return normalize(r5_unpack_direction(packed));
}

float r5_pull_physical_hemi(R5GeometryRecord geometry, uint vertexIndex)
{
    uint packed = r5_physical_uint(r5_physical_vertex_address(
        geometry, vertexIndex, geometry.normalOffsetBytes));
    return float((packed >> 24u) & 0xffu) * (1.0 / 255.0);
}

float2 r5_pull_physical_uv0(R5GeometryRecord geometry, uint vertexIndex)
{
    return asfloat(r5_physical_uint2(r5_physical_vertex_address(
        geometry, vertexIndex, geometry.uv0OffsetBytes)));
}

float r5_pull_physical_vegetation_rigidity(
    R5GeometryRecord geometry, uint vertexIndex)
{
    return asfloat(r5_physical_uint(r5_physical_vertex_address(
        geometry, vertexIndex, geometry.vegetationOffsetBytes)));
}

float2 r5_pull_physical_lod_uv1(R5GeometryRecord geometry, uint vertexIndex)
{
    return asfloat(r5_physical_uint2(r5_physical_vertex_address(
        geometry, vertexIndex, geometry.positionOffsetBytes + 28u)));
}

float3 r5_pull_physical_lod_parameters(
    R5GeometryRecord geometry, uint vertexIndex)
{
    return r5_unpack_lod_parameters(r5_physical_uint3(r5_physical_vertex_address(
        geometry, vertexIndex, geometry.positionOffsetBytes + 36u)));
}

// Tangent and binormal.
uint2 r5_pull_physical_tangents(R5GeometryRecord geometry, uint vertexIndex)
{
    return r5_physical_uint2(r5_physical_vertex_address(
        geometry, vertexIndex, geometry.positionOffsetBytes + 36u));
}

uint4 r5_pull_physical_bone_indices(
    R5GeometryRecord geometry, uint vertexIndex)
{
    return r5_physical_uint4(r5_physical_vertex_address(
        geometry, vertexIndex, geometry.boneIndexOffsetBytes));
}

float4 r5_pull_physical_bone_weights(
    R5GeometryRecord geometry, uint vertexIndex)
{
    return asfloat(r5_physical_uint4(r5_physical_vertex_address(
        geometry, vertexIndex, geometry.boneWeightOffsetBytes)));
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
    return normalize(r5_unpack_direction(packed));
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
    return r5_unpack_lod_parameters(vertexData.Load3(r5_vertex_address(
        geometry, vertexIndex, geometry.positionOffsetBytes + 36u)));
}

uint2 r5_pull_tangents(ByteAddressBuffer vertexData,
    R5GeometryRecord geometry, uint vertexIndex)
{
    return vertexData.Load2(r5_vertex_address(geometry, vertexIndex,
        geometry.positionOffsetBytes + 36u));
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
