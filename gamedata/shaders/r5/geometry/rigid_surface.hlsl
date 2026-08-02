#include "common/abi_types.hlsl"
#include "common/transforms.hlsl"
#include "common/vertex_pulling.hlsl"
#include "common/surface.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_geometries StructuredBuffer<R5GeometryRecord> geometries;
XRAY_R5_BINDING_instances StructuredBuffer<R5InstanceRecord> instances;
XRAY_R5_BINDING_draws StructuredBuffer<R5DrawRecord> draws;
XRAY_R5_BINDING_indexData ByteAddressBuffer indexData;
XRAY_R5_BINDING_vertexData ByteAddressBuffer vertexData;
XRAY_R5_BINDING_materials StructuredBuffer<R5MaterialRecord> materials;
XRAY_R5_BINDING_materialTextures Texture2D<float4> materialTextures[];
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
#ifdef XRAY_R5_BINDING_skins
XRAY_R5_BINDING_skins StructuredBuffer<R5SkinMatrix> skins;
#endif

struct R5RigidVertexOutput
{
    float4 position : SV_Position;
    float3 worldPosition : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
    float2 uv0 : TEXCOORD2;
    nointerpolation uint materialIndex : TEXCOORD3;
    float hemi : TEXCOORD4;
};

R5RigidVertexOutput vs_rigid(uint indirectVertex : SV_VertexID,
    [[vk::builtin("DrawIndex")]] uint drawId : DRAW_ID)
{
    R5DrawRecord draw = draws[drawId];
    R5GeometryRecord geometry = geometries[draw.geometryIndex];
    R5InstanceRecord instance = instances[draw.instanceIndex];
    uint vertexIndex = r5_pull_index(indexData, geometry, draw, indirectVertex);
    float3 worldPosition = r5_transform_position(
        instance, r5_pull_position(vertexData, geometry, vertexIndex));

    R5RigidVertexOutput output;
    output.position = mul(frameData[0].viewProjection, float4(worldPosition, 1.0));
    output.worldPosition = worldPosition;
    output.worldNormal = r5_transform_direction(
        instance, r5_pull_normal(vertexData, geometry, vertexIndex));
    output.uv0 = r5_pull_uv0(vertexData, geometry, vertexIndex);
    output.materialIndex = draw.materialIndex == XRAY_R5_INVALID_INDEX ?
        instance.materialIndex : draw.materialIndex;
    output.hemi = r5_pull_hemi(vertexData, geometry, vertexIndex);
    return output;
}

#ifdef XRAY_R5_BINDING_skins
R5RigidVertexOutput vs_skinned(uint indirectVertex : SV_VertexID,
    [[vk::builtin("DrawIndex")]] uint drawId : DRAW_ID)
{
    R5DrawRecord draw = draws[drawId];
    R5GeometryRecord geometry = geometries[draw.geometryIndex];
    R5InstanceRecord instance = instances[draw.instanceIndex];
    uint vertexIndex = r5_pull_index(indexData, geometry, draw, indirectVertex);
    float3 localPosition = r5_pull_position(vertexData, geometry, vertexIndex);
    float3 localNormal = r5_pull_normal(vertexData, geometry, vertexIndex);
    uint4 boneIndices = r5_pull_bone_indices(vertexData, geometry, vertexIndex);
    float4 boneWeights = r5_pull_bone_weights(vertexData, geometry, vertexIndex);
    boneWeights /= max(dot(boneWeights, 1.0), 0.0001);

    float3 skinnedPosition = 0.0;
    float3 skinnedNormal = 0.0;
    [unroll]
    for (uint influence = 0u; influence != 4u; ++influence)
    {
        R5SkinMatrix skin = skins[instance.skinPaletteOffset + boneIndices[influence]];
        skinnedPosition += r5_skin_position(skin, localPosition) * boneWeights[influence];
        skinnedNormal += r5_skin_direction(skin, localNormal) * boneWeights[influence];
    }
    float3 worldPosition = r5_transform_position(instance, skinnedPosition);

    R5RigidVertexOutput output;
    output.position = mul(frameData[0].viewProjection, float4(worldPosition, 1.0));
    output.worldPosition = worldPosition;
    output.worldNormal = r5_transform_direction(instance, normalize(skinnedNormal));
    output.uv0 = r5_pull_uv0(vertexData, geometry, vertexIndex);
    output.materialIndex = draw.materialIndex == XRAY_R5_INVALID_INDEX ?
        instance.materialIndex : draw.materialIndex;
    output.hemi = r5_pull_hemi(vertexData, geometry, vertexIndex);
    return output;
}
#endif

struct R5GBufferOutput
{
    XRAY_R5_COLOR_OUTPUT_albedo float4 albedo : SV_Target0;
    XRAY_R5_COLOR_OUTPUT_normalGloss float4 normalGloss : SV_Target1;
    XRAY_R5_COLOR_OUTPUT_material float4 material : SV_Target2;
};

R5GBufferOutput ps_surface(R5RigidVertexOutput input)
{
    R5MaterialRecord material = materials[input.materialIndex];
    uint textureIndex = NonUniformResourceIndex(material.baseTexture);
    uint samplerIndex = NonUniformResourceIndex(material.samplerIndex);
    float4 base = materialTextures[textureIndex].Sample(
        materialSamplers[samplerIndex], input.uv0);
    clip(base.a - material.alphaReference);

    R5SurfaceData surface;
    surface.albedo = base.rgb;
    surface.opacity = base.a;
    surface.worldNormal = normalize(input.worldNormal);
    surface.gloss = material.glossFactor;
    surface.hemi = saturate(input.hemi * material.hemiFactor);
    surface.ao = 1.0;
    surface.emissive = base.rgb * material.emissiveFactor;
    surface.materialClass = material.flags;

    R5GBufferOutput output;
    output.albedo = float4(surface.albedo, surface.opacity);
    output.normalGloss = float4(r5_encode_normal_octahedron(surface.worldNormal),
        surface.gloss, surface.hemi);
    output.material = float4(surface.ao, surface.emissive.r,
        surface.emissive.g, surface.emissive.b);
    return output;
}
