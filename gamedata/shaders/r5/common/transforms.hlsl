#ifndef XRAY_R5_TRANSFORMS_HLSL
#define XRAY_R5_TRANSFORMS_HLSL

#include "common/abi_types.hlsl"

float3 r5_transform_position(R5InstanceRecord instance, float3 position)
{
    float4 homogeneous = float4(position, 1.0);
    return float3(dot(instance.worldRow0, homogeneous),
        dot(instance.worldRow1, homogeneous), dot(instance.worldRow2, homogeneous));
}

float3 r5_transform_direction(R5InstanceRecord instance, float3 direction)
{
    return normalize(float3(dot(instance.worldRow0.xyz, direction),
        dot(instance.worldRow1.xyz, direction), dot(instance.worldRow2.xyz, direction)));
}

// The hemisphere of R4 deffer_model_*.vs.
float r5_object_hemi(R5InstanceRecord instance, float3 worldNormal)
{
    float3 faces = select(worldNormal < 0.0, instance.vegetationColorBias.xyz,
        instance.vegetationColorScale.xyz);
    return saturate(dot(faces, abs(worldNormal)));
}

float3 r5_skin_position(R5SkinMatrix skin, float3 position)
{
    float4 homogeneous = float4(position, 1.0);
    return float3(dot(skin.row0, homogeneous), dot(skin.row1, homogeneous),
        dot(skin.row2, homogeneous));
}

float3 r5_skin_direction(R5SkinMatrix skin, float3 direction)
{
    return float3(dot(skin.row0.xyz, direction), dot(skin.row1.xyz, direction),
        dot(skin.row2.xyz, direction));
}

#endif
