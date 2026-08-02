#include "common/abi_types.hlsl"
#include "common/surface.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_gbufferAlbedo Texture2D<float4> gbufferAlbedo;
XRAY_R5_BINDING_gbufferNormalGloss Texture2D<float4> gbufferNormalGloss;
XRAY_R5_BINDING_gbufferMaterial Texture2D<float4> gbufferMaterial;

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

    R5LightingOutput output;
    output.sceneColor = float4(albedo.rgb * (ambient + hemi + sun) + material.yzw,
        albedo.a);
    return output;
}
