#include "common/abi_types.hlsl"
#include "common/forward_blend.hlsl"
#include "common/transforms.hlsl"
#include "common/vertex_pulling.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_geometries StructuredBuffer<R5GeometryRecord> geometries;
XRAY_R5_BINDING_dynamicGeometries StructuredBuffer<R5GeometryRecord> dynamicGeometries;
XRAY_R5_BINDING_instances StructuredBuffer<R5InstanceRecord> instances;
XRAY_R5_BINDING_draws StructuredBuffer<R5DrawRecord> draws;
XRAY_R5_BINDING_dynamicIndexData ByteAddressBuffer dynamicIndexData;
XRAY_R5_BINDING_dynamicVertexData ByteAddressBuffer dynamicVertexData;
XRAY_R5_BINDING_materials StructuredBuffer<R5MaterialRecord> materials;
XRAY_R5_BINDING_materialTextures Texture2D<float4> materialTextures[];
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];

struct R5WallmarkVertexOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float age : TEXCOORD1;
    nointerpolation uint materialIndex : TEXCOORD2;
    nointerpolation uint drawFlags : TEXCOORD3;
    nointerpolation uint samplerIndex : TEXCOORD4;
};

// R4 wmark_shift lifts level decals off the surface they lie on.
float3 r5_decal_shift(R5FrameData frame, float3 position, float3 normal)
{
    float3 eye = frame.cameraPosition.xyz;
    float3 viewDirection = normalize(frame.viewProjection[3].xyz);
    float shift = lerp(0.003, 0.011, length(eye - position));
    position += normal * 0.007;
    return position -
        normalize(viewDirection + normalize(position - eye)) * shift;
}

R5WallmarkVertexOutput vs_wallmark(uint drawVertex : SV_VertexID,
    uint drawIndex : SV_InstanceID)
{
    R5FrameData frame = frameData[0];
    R5DrawRecord draw = draws[drawIndex];
    R5InstanceRecord instance = instances[draw.instanceIndex];
    R5WallmarkVertexOutput output;
    float3 worldPosition;
    // A mark is dynamic geometry and stores its age as vertex alpha. A level
    // decal is static geometry. A branch keeps DXC from reading both buffers.
    [branch]
    if ((draw.flags & XRAY_R5_DRAW_DYNAMIC_GEOMETRY) != 0u)
    {
        R5GeometryRecord geometry = dynamicGeometries[draw.geometryIndex];
        uint vertexIndex = r5_pull_index(
            dynamicIndexData, geometry, draw, drawVertex);
        worldPosition = r5_transform_position(instance,
            r5_pull_position(dynamicVertexData, geometry, vertexIndex));
        output.uv = r5_pull_uv0(dynamicVertexData, geometry, vertexIndex);
        output.age = r5_pull_hemi(dynamicVertexData, geometry, vertexIndex);
        output.samplerIndex = XRAY_R5_SAMPLER_CLAMP;
    }
    else
    {
        R5GeometryRecord geometry = geometries[draw.geometryIndex];
        uint vertexIndex = r5_pull_physical_index(geometry, draw, drawVertex);
        worldPosition = r5_decal_shift(frame,
            r5_transform_position(instance,
                r5_pull_physical_position(geometry, vertexIndex)),
            r5_transform_direction(instance,
                r5_pull_physical_normal(geometry, vertexIndex)));
        output.uv = r5_pull_physical_uv0(geometry, vertexIndex);
        output.age = 0.0;
        output.samplerIndex = 0u;
    }
    output.position = mul(frame.viewProjection, float4(worldPosition, 1.0));
    // R4 r__wallmark_shift_pp moves the projection of the whole pass.
    output.position.z -= 0.0001;
    output.materialIndex = draw.materialIndex == XRAY_R5_INVALID_INDEX ?
        instance.materialIndex : draw.materialIndex;
    output.drawFlags = draw.flags;
    return output;
}

struct R5WallmarkOutput
{
    XRAY_R5_COLOR_OUTPUT_albedo float4 albedo : SV_Target0;
    XRAY_R5_DESTINATION_FACTOR_albedo float4 destinationFactor : SV_Target1;
};

R5WallmarkOutput ps_wallmark(R5WallmarkVertexOutput input)
{
    R5MaterialRecord material = materials[input.materialIndex];
    uint textureIndex = NonUniformResourceIndex(material.baseTexture);
    float4 source = materialTextures[textureIndex].Sample(
        materialSamplers[NonUniformResourceIndex(input.samplerIndex)], input.uv);
    // R4 stub_default_ma fades a mark to the color that Multiply2x ignores.
    source.rgb = lerp(source.rgb, 128.0 / 255.0, input.age);

    // The blend state keeps the destination alpha, which holds the domain.
    R5BlendOutput blended = r5_blend_output(input.drawFlags, source);
    R5WallmarkOutput output;
    output.albedo = float4(blended.color, 0.0);
    output.destinationFactor = float4(blended.destinationFactor, 1.0);
    return output;
}
