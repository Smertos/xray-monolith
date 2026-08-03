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
    nointerpolation float uvFlip : TEXCOORD2;
    float3 worldPosition : TEXCOORD3;
};

R5RainVertex vs_rain(uint vertex : SV_VertexID)
{
    R5FrameData frame = frameData[0];
    uint drop = vertex / 6u;
    uint cornerIndex = vertex % 6u;
    static const uint corners[6] = {0u, 1u, 2u, 2u, 1u, 3u};
    uint corner = corners[cornerIndex];

    R5RainVertex output;
    bool head = corner < 2u;
    bool positiveSide = corner == 1u || corner == 3u;
    output.uv = float2(head ? 1.0 : 0.0,
        positiveSide ? 0.0 : 1.0);
    float density = saturate(frame.rainColorAndDensity.a);
    uint activeDrops = density > 0.0001 ? min((uint)floor(
        0.01 * (1.0 + density * 99.0) * R5_RAIN_DROP_COUNT),
        R5_RAIN_DROP_COUNT) : 0u;
    output.alpha = density * 0.5 + 0.5;
    output.uvFlip = 0.0;
    output.worldPosition = 0.0;
    if (drop >= activeDrops)
    {
        output.position = float4(2.0, 2.0, 2.0, 1.0);
        output.alpha = 0.0;
        return output;
    }

    float windStrength = saturate(frame.weatherWind.z);
    float2 windDirection = normalize(frame.weatherWind.xy);
    float windTilt = radians(35.0) * windStrength;
    float3 rainAxis = normalize(float3(windDirection.x * sin(windTilt),
        -cos(windTilt), windDirection.y * sin(windTilt)));

    float speed = lerp(40.0, 80.0, r5_hash(drop * 5u + 4u)) *
        clamp(windStrength * 1.5, 0.5, 1.0);
    float travel = r5_hash(drop * 3u + 3u) * 30.0 +
        frame.timeAndFrame.x * speed;
    uint lifetime = (uint)floor(travel / 30.0);
    float fall = frac(travel / 30.0);
    uint lifetimeSeed = drop * 747796405u + lifetime * 2891336453u;
    output.uvFlip = r5_hash(lifetimeSeed + 5u);

    float4 farWorld = mul(frame.inverseViewProjection,
        float4(0.0, 0.0, 1.0, 1.0));
    float3 cameraForward = normalize(farWorld.xyz / farWorld.w -
        frame.cameraPosition.xyz);
    float2 forward = cameraForward.xz;
    forward = dot(forward, forward) > 0.0001 ? normalize(forward) :
        float2(0.0, 1.0);
    float2 sourceOffset = windDirection * tan(windTilt) * 20.0;
    float2 randomPosition = float2(r5_hash(lifetimeSeed + 1u),
        r5_hash(lifetimeSeed + 2u)) * 30.0 - 15.0;
    float3 center = frame.cameraPosition.xyz +
        float3(forward.x * 5.0 + sourceOffset.x + randomPosition.x,
            20.0 - fall * 30.0,
            forward.y * 5.0 + sourceOffset.y + randomPosition.y);

    float deviation = radians(15.0) * (1.5 - windStrength) *
        (r5_hash(lifetimeSeed + 3u) * 2.0 - 1.0);
    float azimuth = r5_hash(lifetimeSeed + 4u) * 6.28318530718;
    float3 streakDirection = normalize(rainAxis * cos(deviation) +
        float3(cos(azimuth), 0.0, sin(azimuth)) * sin(deviation));
    float3 viewDirection = normalize(frame.cameraPosition.xyz - center);
    float3 side = cross(streakDirection, viewDirection);
    float sideLength = length(side);
    side = sideLength > 0.0001 ? side / sideLength : float3(1.0, 0.0, 0.0);
    float dropLength = 5.0 * output.alpha;
    float along = head ? 0.0 : -dropLength;
    float across = positiveSide ? 0.30 : -0.30;
    float3 world = center + streakDirection * along + side * across;
    output.worldPosition = world;
    output.position = mul(frame.viewProjection, float4(world, 1.0));
    return output;
}

struct R5RainOutput
{
    XRAY_R5_COLOR_OUTPUT_overlay float4 overlay : SV_Target0;
};

R5RainOutput ps_rain(R5RainVertex input)
{
    R5FrameData frame = frameData[0];
    int2 pixel = int2(input.position.xy);
    float sceneWindowDepth = sceneDepth.Load(int3(pixel, 0));
    if (input.alpha <= 0.0 ||
        input.position.z > sceneWindowDepth + 0.0001)
    {
        discard;
    }
    float2 uv = input.uv;
    if (input.uvFlip > 0.5)
        uv = 1.0 - uv;
    float4 texel = rainTexture.Sample(materialSamplers[0], uv);

    float4 farWorld = mul(frame.inverseViewProjection,
        float4(0.0, 0.0, 1.0, 1.0));
    float3 cameraForward = normalize(farWorld.xyz / farWorld.w -
        frame.cameraPosition.xyz);
    float viewDistance = dot(input.worldPosition - frame.cameraPosition.xyz,
        cameraForward);
    float fogRange = max(frame.fogParameters.y - frame.fogParameters.x, 0.0001);
    float fog = saturate((frame.fogParameters.y - viewDistance) / fogRange);

    float softFade = 1.0;
    if (sceneWindowDepth < 0.999999)
    {
        float2 screenUv = input.position.xy *
            frame.resolutionAndInvResolution.zw;
        float2 ndc = screenUv * 2.0 - 1.0;
        float4 sceneWorld = mul(frame.inverseViewProjection,
            float4(ndc, sceneWindowDepth, 1.0));
        float3 scenePosition = sceneWorld.xyz / sceneWorld.w;
        float sceneDistance = distance(scenePosition,
            frame.cameraPosition.xyz);
        float particleDistance = distance(input.worldPosition,
            frame.cameraPosition.xyz);
        float separation = saturate((sceneDistance - particleDistance - 0.1) *
            1.3);
        softFade = separation <= 0.5 ? 2.0 * separation * separation :
            1.0 - 2.0 * (1.0 - separation) * (1.0 - separation);
    }

    float alpha = saturate(texel.a * input.alpha * fog * fog * softFade);
    R5RainOutput output;
    output.overlay = float4(frame.rainColorAndDensity.rgb * texel.rgb *
        softFade, alpha);
    return output;
}
