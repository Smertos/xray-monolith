#include "common/abi_types.hlsl"
#include "common/surface.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_gbufferAlbedo Texture2D<float4> gbufferAlbedo;
XRAY_R5_BINDING_gbufferNormalGloss Texture2D<float4> gbufferNormalGloss;
XRAY_R5_BINDING_gbufferMaterial Texture2D<float4> gbufferMaterial;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_lights StructuredBuffer<R5LightRecord> lights;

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
    if (depth < 0.999999)
    {
        float2 uv = input.position.xy *
            frameData[0].resolutionAndInvResolution.zw;
        float4 world = mul(frameData[0].inverseViewProjection,
            float4(uv * 2.0 - 1.0, depth, 1.0));
        float3 worldPosition = world.xyz / world.w;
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
        albedo.a);
    return output;
}
