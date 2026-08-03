#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_skyScene Texture2D<float4> skyScene;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_cloud0 Texture2D<float4> cloud0;
XRAY_R5_BINDING_cloud1 Texture2D<float4> cloud1;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];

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

struct R5CloudOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
};

R5CloudOutput ps_clouds(R5FullscreenOutput input)
{
    int2 pixel = int2(input.position.xy);
    float4 color = skyScene.Load(int3(pixel, 0));
    R5FrameData frame = frameData[0];
    if (frame.cloudsColor.a > 0.0001 &&
        sceneDepth.Load(int3(pixel, 0)) >= 0.999999)
    {
        float2 uv = input.position.xy * frame.resolutionAndInvResolution.zw;
        float2 ndc = uv * 2.0 - 1.0;
        float4 world = mul(frame.inverseViewProjection,
            float4(ndc, 1.0, 1.0));
        float3 direction = normalize(world.xyz / world.w -
            frame.cameraPosition.xyz);
        float angle = -frame.skyRotationAndPadding.x;
        float sine;
        float cosine;
        sincos(angle, sine, cosine);
        direction = float3(cosine * direction.x + sine * direction.z,
            direction.y, -sine * direction.x + cosine * direction.z);

        // R4 renders a unit hemisphere scaled by (10, 0.4, 10).
        // Intersecting a centered view ray with that ellipsoid produces the
        // same local position without carrying a dedicated cloud mesh.
        float3 localPosition = normalize(direction / float3(10.0, 0.4, 10.0));
        if (localPosition.y > 0.0)
        {
            const float2 direction0 = float2(-0.70710678, 0.70710678);
            const float2 direction1 = float2(-0.92387953, 0.38268343);
            float time = frame.timeAndFrame.x;
            float2 tc0 = localPosition.xz * 0.7 + direction0 * time * 0.01;
            float2 tc1 = localPosition.xz * 2.8 + direction1 * time * 0.005;
            float4 clouds = frame.cloudsColor *
                (cloud0.Sample(materialSamplers[0], tc0) +
                    cloud1.Sample(materialSamplers[0], tc1));
            clouds.a *= pow(saturate(localPosition.y), 25.0);
            color.rgb = lerp(color.rgb, clouds.rgb, saturate(clouds.a));
        }
    }

    R5CloudOutput output;
    output.sceneColor = float4(color.rgb, 1.0);
    return output;
}
