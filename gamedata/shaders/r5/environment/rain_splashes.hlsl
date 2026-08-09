#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_splashes StructuredBuffer<R5RainSplashRecord> splashes;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_rainTexture Texture2D<float4> rainTexture;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];

struct R5SplashVertex
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float alpha : TEXCOORD1;
};

R5SplashVertex vs_splash(uint vertex : SV_VertexID,
    uint splashIndex : SV_InstanceID)
{
    static const float2 corners[6] = {
        float2(-1.0, -1.0), float2(1.0, -1.0), float2(-1.0, 1.0),
        float2(-1.0, 1.0), float2(1.0, -1.0), float2(1.0, 1.0)};
    R5FrameData frame = frameData[0];
    R5RainSplashRecord splash = splashes[splashIndex];
    float2 corner = corners[vertex % 6u];
    bool active = splash.state == frame.rainSimulation.x;
    float life = active ?
        saturate(splash.age / max(splash.lifetime, 0.0001)) : 1.0;
    float sineValue;
    float cosineValue;
    sincos(splash.rotation, sineValue, cosineValue);
    float2 rotated = float2(corner.x * cosineValue - corner.y * sineValue,
        corner.x * sineValue + corner.y * cosineValue);
    float3 toCamera = normalize(frame.cameraPosition.xyz - splash.position);
    float3 right = cross(float3(0.0, 1.0, 0.0), toCamera);
    right = dot(right, right) > 0.0001 ? normalize(right) :
        float3(1.0, 0.0, 0.0);
    float3 up = normalize(cross(toCamera, right));
    float3 world = splash.position +
        (right * rotated.x + up * rotated.y) *
        splash.scale * (1.0 - life);
    R5SplashVertex output;
    output.position = active ?
        mul(frame.viewProjection, float4(world, 1.0)) :
        float4(2.0, 2.0, 2.0, 1.0);
    output.uv = corner * 0.5 + 0.5;
    output.alpha = (1.0 - life) * saturate(frame.rainColorAndDensity.a);
    return output;
}

struct R5SplashOutput
{
    XRAY_R5_COLOR_OUTPUT_overlay float4 overlay : SV_Target0;
};

R5SplashOutput ps_splash(R5SplashVertex input)
{
    float2 radial = input.uv * 2.0 - 1.0;
    float radius = length(radial);
    float ring = smoothstep(0.92, 0.68, radius) *
        smoothstep(0.35, 0.62, radius);
    int2 pixel = int2(input.position.xy);
    float sceneWindowDepth = sceneDepth.Load(int3(pixel, 0));
    float intersectionFade = saturate(
        (sceneWindowDepth - input.position.z + 0.001) * 400.0);
    float4 texel = rainTexture.Sample(materialSamplers[0], input.uv);
    float alpha = ring * texel.a * input.alpha * intersectionFade;
    if (alpha <= 0.001)
        discard;
    R5SplashOutput output;
    output.overlay = float4(
        frameData[0].rainColorAndDensity.rgb * texel.rgb, alpha);
    return output;
}
