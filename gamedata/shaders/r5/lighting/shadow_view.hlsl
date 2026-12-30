#ifndef XRAY_R5_SHADOW_VIEW_HLSL
#define XRAY_R5_SHADOW_VIEW_HLSL

#include "common/abi_types.hlsl"

// The lights read the material table at 0 when a normal faces away from them, and
// there it is black. So a shadow map matters only where one of the normals faces the
// lamp. Rain can tilt the first one later.
bool r5_shadow_view_matters(float3 normal, float3 receiverNormal, float3 toLight)
{
    return dot(normal, toLight) > 0.0 || dot(receiverNormal, toLight) > 0.0;
}

// The view of a point light that sees a position, in the order of r4_point_shadow_faces.
uint r5_point_shadow_face(float3 toLight)
{
    float3 size = abs(toLight);
    return size.x >= size.y && size.x >= size.z ? (toLight.x < 0.0 ? 0u : 1u) :
        (size.y >= size.z ? (toLight.y < 0.0 ? 2u : 3u) : (toLight.z < 0.0 ? 4u : 5u));
}

// A bit for each view that the lights may choose at a position. On the border of two
// views the rounding decides, so both count.
uint r5_point_shadow_faces(float3 toLight)
{
    uint face = r5_point_shadow_face(toLight);
    float3 shorter = toLight;
    shorter[face / 2u] *= 0.999;
    return (1u << face) | (1u << r5_point_shadow_face(shorter));
}

float r5_spot_cosine(R5LightRecord light)
{
    return cos(light.directionAndCone.w * 0.5);
}

bool r5_in_spot(R5LightRecord light, R5LocalShadowRecord projection, float3 worldPosition,
    float3 lightDirection)
{
    float axialDistance = mul(projection.viewProjection, float4(worldPosition, 1.0)).w;
    return axialDistance > 0.0 && axialDistance <= light.positionAndRange.w &&
        -dot(lightDirection, projection.axisAndTexel.xyz) >= r5_spot_cosine(light);
}

// Whether a position lies in the volume that R4 draws for a light.
bool r5_in_light_volume(StructuredBuffer<R5LocalShadowRecord> localShadows,
    R5LightRecord light, float3 position)
{
    float3 toLight = light.positionAndRange.xyz - position;
    if (light.type == XRAY_R5_LIGHT_SPOT && light.projectionIndex != XRAY_R5_INVALID_INDEX)
        return r5_in_spot(light, localShadows[light.projectionIndex], position,
            normalize(toLight));
    return dot(toLight, toLight) <= light.positionAndRange.w * light.positionAndRange.w;
}

#endif
