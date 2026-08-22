#include "common/abi_types.hlsl"
#include "common/transforms.hlsl"
#include "common/vertex_pulling.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_dynamicGeometries StructuredBuffer<R5GeometryRecord> dynamicGeometries;
XRAY_R5_BINDING_instances StructuredBuffer<R5InstanceRecord> instances;
XRAY_R5_BINDING_draws StructuredBuffer<R5DrawRecord> draws;
XRAY_R5_BINDING_dynamicIndexData ByteAddressBuffer dynamicIndexData;
XRAY_R5_BINDING_dynamicVertexData ByteAddressBuffer dynamicVertexData;
XRAY_R5_BINDING_materials StructuredBuffer<R5MaterialRecord> materials;
XRAY_R5_BINDING_materialTextures Texture2D<float4> materialTextures[];
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];

struct R5ParticleVertexOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
    nointerpolation uint materialIndex : TEXCOORD1;
};

R5ParticleVertexOutput vs_particle(uint indirectVertex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    R5DrawRecord draw = draws[visibleDrawIndex];
    R5GeometryRecord geometry = dynamicGeometries[draw.geometryIndex];
    uint vertexIndex = r5_pull_index(
        dynamicIndexData, geometry, draw, indirectVertex);
    float3 localPosition = r5_pull_position(
        dynamicVertexData, geometry, vertexIndex);
    R5InstanceRecord instance = instances[draw.instanceIndex];
    float3 worldPosition = r5_transform_position(instance, localPosition);
    uint packedColor = dynamicVertexData.Load(r5_vertex_address(
        geometry, vertexIndex, geometry.normalOffsetBytes));

    R5ParticleVertexOutput output;
    output.position = r5_apply_draw_depth_range(
        mul(r5_draw_view_projection(frameData[0], draw.flags),
            float4(worldPosition, 1.0)), draw.flags);
    output.uv = r5_pull_uv0(dynamicVertexData, geometry, vertexIndex);
    output.color = float4(
        float((packedColor >> 16u) & 0xffu),
        float((packedColor >> 8u) & 0xffu),
        float(packedColor & 0xffu),
        float((packedColor >> 24u) & 0xffu)) * (1.0 / 255.0);
    output.materialIndex = draw.materialIndex == XRAY_R5_INVALID_INDEX ?
        instance.materialIndex : draw.materialIndex;
    return output;
}

struct R5ParticleOutput
{
    XRAY_R5_COLOR_OUTPUT_overlay float4 overlay : SV_Target0;
};

R5ParticleOutput ps_particle(R5ParticleVertexOutput input)
{
    R5MaterialRecord material = materials[input.materialIndex];
    uint textureIndex = NonUniformResourceIndex(material.baseTexture);
    uint samplerIndex = NonUniformResourceIndex(material.samplerIndex);
    float4 base = materialTextures[textureIndex].Sample(
        materialSamplers[samplerIndex], input.uv) * input.color;
    clip(base.a - (1.0 / 255.0));
    R5ParticleOutput output;
    output.overlay = float4(base.rgb, saturate(base.a));
    return output;
}
