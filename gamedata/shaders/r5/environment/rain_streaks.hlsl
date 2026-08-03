#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_rainTexture Texture2D<float4> rainTexture;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];

static const uint R5_RAIN_DROP_COUNT = 2500u;

float r5_hash(uint value)
{
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    value ^= value >> 16;
    return (float)value * (1.0 / 4294967296.0);
}

struct R5RainVertex
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float alpha : TEXCOORD1;
};

R5RainVertex vs_rain(uint vertex : SV_VertexID)
{
    R5FrameData frame = frameData[0];
    uint drop = vertex / 6u;
    uint cornerIndex = vertex % 6u;
    static const uint corners[6] = {0u, 1u, 2u, 2u, 1u, 3u};
    uint corner = corners[cornerIndex];

    R5RainVertex output;
    output.uv = float2((corner == 1u || corner == 3u) ? 1.0 : 0.0,
        corner >= 2u ? 1.0 : 0.0);
    float density = saturate(frame.rainColorAndDensity.a);
    output.alpha = density;
    if (drop >= min((uint)ceil(density * R5_RAIN_DROP_COUNT),
            R5_RAIN_DROP_COUNT))
    {
        output.position = float4(2.0, 2.0, 2.0, 1.0);
        output.alpha = 0.0;
        return output;
    }

    float angle = r5_hash(drop * 3u + 1u) * 6.28318530718;
    float radius = sqrt(r5_hash(drop * 3u + 2u)) * 15.0;
    float heightSeed = r5_hash(drop * 3u + 3u);
    float fall = frac(heightSeed - frame.timeAndFrame.x *
        lerp(0.35, 0.75, r5_hash(drop * 5u + 4u)));
    float3 center = frame.cameraPosition.xyz +
        float3(cos(angle) * radius, -10.0 + fall * 30.0,
            sin(angle) * radius);

    float2 wind = frame.windDirectionAndStrength.xy;
    float windLength = length(wind);
    float3 streakDirection = normalize(float3(
        windLength > 0.0001 ? wind.x : 0.0, -4.0,
        windLength > 0.0001 ? wind.y : 0.0));
    float3 viewDirection = normalize(frame.cameraPosition.xyz - center);
    float3 side = cross(streakDirection, viewDirection);
    float sideLength = length(side);
    side = sideLength > 0.0001 ? side / sideLength : float3(1.0, 0.0, 0.0);
    float along = corner >= 2u ? -2.5 : 2.5;
    float across = (corner == 1u || corner == 3u) ? 0.15 : -0.15;
    float3 world = center + streakDirection * along + side * across;
    output.position = mul(frame.viewProjection, float4(world, 1.0));
    return output;
}

struct R5RainOutput
{
    XRAY_R5_COLOR_OUTPUT_overlay float4 overlay : SV_Target0;
};

R5RainOutput ps_rain(R5RainVertex input)
{
    int2 pixel = int2(input.position.xy);
    if (input.alpha <= 0.0 ||
        input.position.z > sceneDepth.Load(int3(pixel, 0)) + 0.0001)
    {
        discard;
    }
    float4 texel = rainTexture.Sample(materialSamplers[0], input.uv);
    float alpha = saturate(texel.a * input.alpha * 0.7);
    R5RainOutput output;
    output.overlay = float4(frameData[0].rainColorAndDensity.rgb * texel.rgb,
        alpha);
    return output;
}
