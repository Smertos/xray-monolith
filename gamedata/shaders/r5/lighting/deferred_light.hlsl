#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/surface.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_sunShadowData StructuredBuffer<R5SunShadowData> sunShadowData;
XRAY_R5_BINDING_gbufferAlbedo Texture2D<float4> gbufferAlbedo;
XRAY_R5_BINDING_gbufferNormalGloss Texture2D<float4> gbufferNormalGloss;
XRAY_R5_BINDING_gbufferMaterial Texture2D<float4> gbufferMaterial;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_sunShadow0 Texture2D<float> sunShadow0;
XRAY_R5_BINDING_sunShadow1 Texture2D<float> sunShadow1;
XRAY_R5_BINDING_sunShadow2 Texture2D<float> sunShadow2;
XRAY_R5_BINDING_lights StructuredBuffer<R5LightRecord> lights;

float r5_sample_sun_shadow_map(Texture2D<float> shadowMap,
    float4x4 viewProjection, float3 worldPosition, float depthBias)
{
    float4 clip = mul(viewProjection, float4(worldPosition, 1.0));
    float3 coordinate = clip.xyz / clip.w;
    float2 uv = coordinate.xy * 0.5 + 0.5;
    if (any(uv <= 0.0) || any(uv >= 1.0) ||
        coordinate.z <= 0.0 || coordinate.z >= 1.0)
        return 1.0;

    uint width;
    uint height;
    shadowMap.GetDimensions(width, height);
    int2 center = int2(uv * float2(width, height));
    float visibility = 0.0;
    [unroll]
    for (int y = -1; y <= 1; ++y)
    {
        [unroll]
        for (int x = -1; x <= 1; ++x)
        {
            int2 tap = clamp(center + int2(x, y), int2(0, 0),
                int2(width, height) - 1);
            float blockerDepth = shadowMap.Load(int3(tap, 0));
            visibility += coordinate.z + depthBias <= blockerDepth ? 1.0 : 0.0;
        }
    }
    return visibility / 9.0;
}

float r5_sun_shadow(float3 worldPosition, float3 normal)
{
    R5FrameData frame = frameData[0];
    R5SunShadowData shadow = sunShadowData[0];
    if ((shadow.settings.x & 7u) == 0u)
        return 1.0;
    float viewDistance = distance(worldPosition, frame.cameraPosition.xyz);
    uint cascade = viewDistance <= shadow.splitDistances.x ? 0u :
        (viewDistance <= shadow.splitDistances.y ? 1u : 2u);
    if (viewDistance > shadow.splitDistances.z ||
        (shadow.settings.x & (1u << cascade)) == 0u)
        return 1.0;

    float sunCosine = dot(normal, -normalize(frame.sunDirection.xyz));
    float3 slopeOffset = normal * sqrt(saturate(1.0 - sunCosine * sunCosine));
    float visibility;
    if (cascade == 0u)
        visibility = r5_sample_sun_shadow_map(sunShadow0,
            shadow.viewProjection0,
            worldPosition + slopeOffset * shadow.normalOffsets.x,
            shadow.depthBias.x);
    else if (cascade == 1u)
        visibility = r5_sample_sun_shadow_map(sunShadow1,
            shadow.viewProjection1,
            worldPosition + slopeOffset * shadow.normalOffsets.y,
            shadow.depthBias.y);
    else
        visibility = r5_sample_sun_shadow_map(sunShadow2,
            shadow.viewProjection2,
            worldPosition + slopeOffset * shadow.normalOffsets.z,
            shadow.depthBias.z);

    if (cascade >= 2u)
        return visibility;
    float split = cascade == 0u ? shadow.splitDistances.x :
        shadow.splitDistances.y;
    float transition = cascade == 0u ?
        shadow.transitionWidths.x : shadow.transitionWidths.y;
    float blend = saturate((viewDistance - (split - transition)) /
        max(transition, 0.0001));
    if (blend <= 0.0)
        return visibility;
    float nextVisibility = cascade == 0u ?
        r5_sample_sun_shadow_map(sunShadow1,
            shadow.viewProjection1,
            worldPosition + slopeOffset * shadow.normalOffsets.y,
            shadow.depthBias.y) :
        r5_sample_sun_shadow_map(sunShadow2,
            shadow.viewProjection2,
            worldPosition + slopeOffset * shadow.normalOffsets.z,
            shadow.depthBias.z);
    return lerp(visibility, nextVisibility, blend);
}

struct R5FullscreenOutput
{
    float4 position : SV_Position;
};

R5FullscreenOutput vs_fullscreen(uint vertex : SV_VertexID)
{
    R5FullscreenOutput output;
    output.position = float4(vertex == 2 ? 3.0 : -1.0,
        vertex == 1 ? 3.0 : -1.0, 0.0, 1.0);
    return output;
}

struct R5LightingOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
};

R5LightingOutput ps_deferred(R5FullscreenOutput input)
{
    int2 pixel = int2(input.position.xy);
    float4 albedo = gbufferAlbedo.Load(int3(pixel, 0));
    float4 normalGloss = gbufferNormalGloss.Load(int3(pixel, 0));
    float4 material = gbufferMaterial.Load(int3(pixel, 0));
    float3 normal = r5_decode_normal_octahedron(normalGloss.xy);
    float3 sunDirection = normalize(frameData[0].sunDirection.xyz);
    float diffuse = saturate(dot(normal, -sunDirection));
    float3 ambient = frameData[0].environmentAmbient.rgb * material.x;
    float hemisphere = normalGloss.w * saturate(normal.y * 0.5 + 0.5);
    float3 hemi = frameData[0].environmentHemi.rgb * hemisphere * material.x;
    float3 sun = frameData[0].sunColor.rgb * diffuse;
    float3 local = 0.0;
    float depth = sceneDepth.Load(int3(pixel, 0));
    if (!r5_is_sky(depth))
    {
        float2 uv = input.position.xy *
            frameData[0].resolutionAndInvResolution.zw;
        float3 worldPosition = r5_world_position(frameData[0],
            r5_decode_draw_domain(albedo.a), uv * 2.0 - 1.0, depth);
        sun *= r5_sun_shadow(worldPosition, normal);
        uint lightCount = min(frameData[0].rendererSettings0.x, 64u);
        [loop]
        for (uint lightIndex = 0u; lightIndex < lightCount; ++lightIndex)
        {
            R5LightRecord light = lights[lightIndex];
            float3 toLight = light.positionAndRange.xyz - worldPosition;
            float distanceSquared = dot(toLight, toLight);
            float rangeSquared = light.positionAndRange.w * light.positionAndRange.w;
            if (distanceSquared >= rangeSquared || rangeSquared <= 0.0001)
                continue;
            float inverseDistance = rsqrt(max(distanceSquared, 0.0001));
            float3 lightDirection = toLight * inverseDistance;
            float attenuation = saturate(1.0 - distanceSquared / rangeSquared);
            attenuation *= attenuation;
            if (light.type == 2u || light.type == 3u)
            {
                float coneCos = cos(light.directionAndCone.w * 0.5);
                float cone = dot(-lightDirection,
                    normalize(light.directionAndCone.xyz));
                attenuation *= smoothstep(coneCos, min(1.0, coneCos + 0.1), cone);
            }
            local += light.colorAndIntensity.rgb *
                (saturate(dot(normal, lightDirection)) * attenuation);
        }
    }

    R5LightingOutput output;
    output.sceneColor = float4(albedo.rgb * (ambient + hemi + sun + local) + material.yzw,
        1.0);
    return output;
}
