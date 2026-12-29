#include "common/abi_types.hlsl"
#include "common/vertex_pulling.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_splashes StructuredBuffer<R5RainSplashRecord> splashes;
XRAY_R5_BINDING_geometries StructuredBuffer<R5GeometryRecord> geometries;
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
    R5FrameData frame = frameData[0];
    R5RainSplashRecord splash = splashes[splashIndex];
    bool active = splash.state == frame.rainSimulation.x &&
        frame.rainSimulation.z != XRAY_R5_INVALID_INDEX &&
        vertex < frame.rainSimulation.w;
    float life = active ?
        saturate(splash.age / max(splash.lifetime, 0.0001)) : 1.0;
    float3 local = 0.0;
    float2 uv = 0.0;
    if (active)
    {
        R5GeometryRecord geometry = geometries[frame.rainSimulation.z];
        uint meshVertex = r5_physical_uint(geometry.indexAddress +
            uint64_t(vertex) * 4u);
        local = r5_pull_physical_position(geometry, meshVertex) *
            splash.scale * (1.0 - life);
        uv = r5_pull_physical_uv0(geometry, meshVertex);
    }
    float sineValue;
    float cosineValue;
    sincos(splash.rotation, sineValue, cosineValue);
    float3 rotated = float3(
        local.x * cosineValue - local.z * sineValue,
        local.y,
        local.x * sineValue + local.z * cosineValue);
    float3 world = splash.position + rotated;
    R5SplashVertex output;
    output.position = active ?
        mul(frame.viewProjection, float4(world, 1.0)) :
        float4(2.0, 2.0, 2.0, 1.0);
    output.uv = uv;
    output.alpha = (1.0 - life) *
        (saturate(frame.rainColorAndDensity.a) * 0.5 + 0.5);
    return output;
}

struct R5SplashOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
};

R5SplashOutput ps_splash(R5SplashVertex input)
{
    float4 texel = rainTexture.Sample(materialSamplers[0], input.uv);
    float alpha = texel.a * input.alpha;
    if (alpha <= 0.001)
        discard;
    R5SplashOutput output;
    output.sceneColor = float4(
        frameData[0].rainColorAndDensity.rgb * texel.rgb, alpha);
    return output;
}
