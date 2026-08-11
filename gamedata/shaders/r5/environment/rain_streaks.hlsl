#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_drops StructuredBuffer<R5RainDropRecord> drops;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_rainTexture Texture2D<float4> rainTexture;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];

struct R5RainVertex
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float alpha : TEXCOORD1;
    nointerpolation float uvFlip : TEXCOORD2;
    float3 worldPosition : TEXCOORD3;
};

R5RainVertex vs_rain(uint vertex : SV_VertexID,
    uint dropIndex : SV_InstanceID)
{
    static const uint corners[6] = {0u, 1u, 2u, 2u, 1u, 3u};
    uint corner = corners[vertex % 6u];
    bool head = corner < 2u;
    bool positiveSide = corner == 1u || corner == 3u;
    R5FrameData frame = frameData[0];
    R5RainDropRecord drop = drops[dropIndex];
    float3 headPosition = drop.positionAndLifetime.xyz;
    float3 tailPosition = drop.previousAndSpeed.xyz;
    float3 motion = headPosition - tailPosition;
    float motionLength = length(motion);
    float3 direction = motionLength > 0.0001 ? motion / motionLength :
        normalize(drop.directionAndState.xyz);
    // R4 gives every streak a 5 m base length and scales it by the visual
    // rain factor (density / 2 + 1 / 2). Do not derive streak length from one
    // frame of simulation motion: that makes rain almost invisible at normal
    // frame rates.
    float density = saturate(frame.rainColorAndDensity.a);
    tailPosition = headPosition - direction * (5.0 * (density * 0.5 + 0.5));
    float3 center = lerp(tailPosition, headPosition, 0.5);
    float3 viewDirection = normalize(frame.cameraPosition.xyz - center);
    float3 side = cross(direction, viewDirection);
    side = dot(side, side) > 0.0001 ? normalize(side) :
        float3(1.0, 0.0, 0.0);
    float width = 0.30 * lerp(0.75, 1.0, drop.variation.y);
    float3 world = (head ? headPosition : tailPosition) +
        side * (positiveSide ? width : -width);

    R5RainVertex output;
    output.position = mul(frame.viewProjection, float4(world, 1.0));
    output.uv = float2(head ? 1.0 : 0.0,
        positiveSide ? 0.0 : 1.0);
    output.alpha = (density * 0.5 + 0.5) *
        lerp(0.8, 1.0, drop.variation.z);
    output.uvFlip = drop.variation.x;
    output.worldPosition = world;
    if (drop.directionAndState.w <= 0.0)
    {
        output.position = float4(2.0, 2.0, 2.0, 1.0);
        output.alpha = 0.0;
    }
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
    float depthSeparation = sceneWindowDepth - input.position.z;
    if (depthSeparation < -0.0001)
        discard;
    float2 uv = input.uvFlip > 0.5 ? 1.0 - input.uv : input.uv;
    float4 texel = rainTexture.Sample(materialSamplers[0], uv);
    float4 farWorld = mul(frame.inverseViewProjection,
        float4(0.0, 0.0, 1.0, 1.0));
    float3 cameraForward = normalize(farWorld.xyz / farWorld.w -
        frame.cameraPosition.xyz);
    float viewDistance = dot(input.worldPosition - frame.cameraPosition.xyz,
        cameraForward);
    float fogRange = max(frame.fogParameters.y - frame.fogParameters.x, 0.0001);
    float fog = saturate((frame.fogParameters.y - viewDistance) / fogRange);
    float nearFade = smoothstep(2.0, 10.0,
        distance(input.worldPosition, frame.cameraPosition.xyz));
    float softIntersection = smoothstep(-0.0001, 0.002, depthSeparation);
    float alpha = saturate(texel.a * input.alpha * fog * fog * nearFade *
        softIntersection);
    R5RainOutput output;
    output.overlay = float4(frame.rainColorAndDensity.rgb * texel.rgb, alpha);
    return output;
}
