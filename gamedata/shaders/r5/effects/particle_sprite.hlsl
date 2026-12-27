#include "common/abi_types.hlsl"
#include "common/forward_blend.hlsl"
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
XRAY_R5_BINDING_depthTexture Texture2D<float> depthTexture;

struct R5ParticleVertexOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
    float fog : TEXCOORD1;
    float clipDepth : TEXCOORD2;
    nointerpolation uint materialIndex : TEXCOORD3;
    nointerpolation uint drawFlags : TEXCOORD4;
};

R5ParticleVertexOutput vs_particle(uint drawVertex : SV_VertexID,
    uint drawIndex : SV_InstanceID)
{
    R5FrameData frame = frameData[0];
    R5DrawRecord draw = draws[drawIndex];
    R5GeometryRecord geometry = dynamicGeometries[draw.geometryIndex];
    uint vertexIndex = r5_pull_index(
        dynamicIndexData, geometry, draw, drawVertex);
    float3 localPosition = r5_pull_position(
        dynamicVertexData, geometry, vertexIndex);
    R5InstanceRecord instance = instances[draw.instanceIndex];
    float3 worldPosition = r5_transform_position(instance, localPosition);
    uint packedColor = dynamicVertexData.Load(r5_vertex_address(
        geometry, vertexIndex, geometry.normalOffsetBytes));
    float4 clipPosition = mul(r5_draw_view_projection(frame, draw.flags),
        float4(worldPosition, 1.0));

    R5ParticleVertexOutput output;
    output.position = r5_apply_draw_depth_range(clipPosition, draw.flags);
    output.uv = r5_pull_uv0(dynamicVertexData, geometry, vertexIndex);
    output.color = float4(
        float((packedColor >> 16u) & 0xffu),
        float((packedColor >> 8u) & 0xffu),
        float(packedColor & 0xffu),
        float((packedColor >> 24u) & 0xffu)) * (1.0 / 255.0);
    output.fog = r5_forward_fog(frame, worldPosition);
    output.clipDepth = clipPosition.z;
    output.materialIndex = draw.materialIndex == XRAY_R5_INVALID_INDEX ?
        instance.materialIndex : draw.materialIndex;
    output.drawFlags = draw.flags;
    return output;
}

struct R5ParticleOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
    XRAY_R5_DESTINATION_FACTOR_sceneColor float4 destinationFactor : SV_Target1;
};

// R4 particle.ps.
R5ParticleOutput ps_particle(R5ParticleVertexOutput input)
{
    R5FrameData frame = frameData[0];
    R5MaterialRecord material = materials[input.materialIndex];
    uint textureIndex = NonUniformResourceIndex(material.baseTexture);
    float4 source = materialTextures[textureIndex].Sample(
        materialSamplers[XRAY_R5_SAMPLER_CLAMP], input.uv) * input.color;
    if (frame.rendererSettings0.y != 0u)
    {
        source *= r5_soft_fade(frame, input.position.xy,
            depthTexture.Load(int3(input.position.xy, 0)), input.clipDepth);
    }
    clip(source.a - (0.01 / 255.0));
    // Only alpha is fogged, so R4 additive and multiplied particles are not.
    source.a *= input.fog * input.fog;

    R5BlendOutput blended = r5_blend_output(input.drawFlags, source);
    R5ParticleOutput output;
    output.sceneColor = float4(blended.color, 0.0);
    output.destinationFactor = float4(blended.destinationFactor, 1.0);
    return output;
}
