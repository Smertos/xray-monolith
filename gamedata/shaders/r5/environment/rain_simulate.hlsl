#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_rainDepth Texture2D<float> rainDepth;
XRAY_R5_BINDING_drops RWStructuredBuffer<R5RainDropRecord> drops;
XRAY_R5_BINDING_splashes RWStructuredBuffer<R5RainSplashRecord> splashes;
XRAY_R5_BINDING_streakCommands RWStructuredBuffer<R5IndirectDraw> streakCommands;
XRAY_R5_BINDING_streakCount RWStructuredBuffer<uint> streakCount;
XRAY_R5_BINDING_splashCommands RWStructuredBuffer<R5IndirectDraw> splashCommands;
XRAY_R5_BINDING_splashCount RWStructuredBuffer<uint> splashCount;

static const uint R5_RAIN_DROP_COUNT = 2500u;
static const uint R5_RAIN_SPLASH_COUNT = 1000u;

uint r5_rain_hash(uint value)
{
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    value ^= value >> 16;
    return value;
}

float r5_rain_random(inout uint seed)
{
    seed = r5_rain_hash(seed);
    return (float)seed * (1.0 / 4294967296.0);
}

float3 r5_rain_camera_forward(R5FrameData frame)
{
    float4 farWorld = mul(frame.inverseViewProjection,
        float4(0.0, 0.0, 1.0, 1.0));
    return normalize(farWorld.xyz / farWorld.w - frame.cameraPosition.xyz);
}

void r5_spawn_drop(uint index, R5FrameData frame,
    inout R5RainDropRecord drop)
{
    uint seed = drop.epoch == frame.rainSimulation.x ?
        r5_rain_hash(drop.seed + 0x9e3779b9u) :
        r5_rain_hash(index ^ (frame.rainSimulation.x * 0x9e3779b9u));
    float3 rainDirection = normalize(frame.rainDirectionAndBias.xyz);
    float3 forward = r5_rain_camera_forward(frame);
    float radius = sqrt(r5_rain_random(seed)) * 15.0;
    float angle = r5_rain_random(seed) * 6.28318530718;
    float2 sourceOffset = float2(rainDirection.x, rainDirection.z) *
        (20.0 / min(rainDirection.y, -0.001));
    float3 position = frame.cameraPosition.xyz + forward * 5.0 +
        float3(sourceOffset.x + cos(angle) * radius, 20.0,
            sourceOffset.y + sin(angle) * radius);
    float deviation = radians(15.0) *
        (1.5 - saturate(frame.weatherWind.z));
    float azimuth = r5_rain_random(seed) * 6.28318530718;
    float spread = (r5_rain_random(seed) * 2.0 - 1.0) * deviation;
    float3 direction = normalize(rainDirection * cos(spread) +
        float3(cos(azimuth), 0.0, sin(azimuth)) * sin(spread));
    float speed = lerp(40.0, 80.0, r5_rain_random(seed)) *
        clamp(frame.weatherWind.z * 1.5, 0.5, 1.0);
    drop.positionAndLifetime = float4(position, 30.0 / max(speed, 0.01));
    drop.previousAndSpeed = float4(position, speed);
    drop.directionAndState = float4(direction, 1.0);
    drop.impactPosition = position;
    drop.seed = seed;
    drop.variation = float3(r5_rain_random(seed),
        r5_rain_random(seed), r5_rain_random(seed));
    drop.epoch = frame.rainSimulation.x;
}

bool r5_rain_impact(R5FrameData frame, float3 previousPosition,
    float3 position, out float3 impactPosition, out bool crossedSurface)
{
    float4 clip = mul(frame.rainViewProjection, float4(position, 1.0));
    float3 ndc = clip.xyz / max(abs(clip.w), 0.00001);
    float2 uv = ndc.xy * 0.5 + 0.5;
    if (any(uv < 0.0) || any(uv > 1.0) || ndc.z < 0.0 || ndc.z > 1.0)
        return false;
    int2 basePixel = clamp(int2(uv * 512.0), int2(0, 0), int2(511, 511));
    float blockerDepth = 1.0;
    [unroll]
    for (int y = 0; y != 2; ++y)
    {
        [unroll]
        for (int x = 0; x != 2; ++x)
        {
            int2 pixel = clamp(basePixel + int2(x, y),
                int2(0, 0), int2(511, 511));
            blockerDepth = min(blockerDepth, rainDepth.Load(int3(pixel, 0)));
        }
    }
    if (blockerDepth >= 1.0 ||
        ndc.z <= blockerDepth + frame.rainDirectionAndBias.w)
        return false;
    float4 previousClip = mul(frame.rainViewProjection,
        float4(previousPosition, 1.0));
    float previousDepth = previousClip.z / max(abs(previousClip.w), 0.00001);
    crossedSurface = previousDepth <=
        blockerDepth + frame.rainDirectionAndBias.w;
    float4 world = mul(frame.inverseRainViewProjection,
        float4(ndc.xy, blockerDepth, 1.0));
    impactPosition = world.xyz / max(abs(world.w), 0.00001);
    return true;
}

void r5_request_splash(R5FrameData frame, R5RainDropRecord drop,
    float3 impactPosition)
{
    uint seed = drop.seed;
    if (r5_rain_random(seed) >= 0.5)
        return;
    uint firstSlot = r5_rain_hash(seed) % R5_RAIN_SPLASH_COUNT;
    [loop]
    for (uint probe = 0u; probe != R5_RAIN_SPLASH_COUNT; ++probe)
    {
        uint slot = (firstSlot + probe) % R5_RAIN_SPLASH_COUNT;
        uint previousState;
        InterlockedCompareExchange(splashes[slot].state, 0u,
            frame.rainSimulation.x, previousState);
        if (previousState != 0u)
            continue;
        R5RainSplashRecord splash;
        splash.position = impactPosition;
        splash.age = 0.0;
        splash.rotation = r5_rain_random(seed) * 6.28318530718;
        splash.lifetime = 0.3;
        splash.scale = 0.25 + r5_rain_random(seed) * 0.45;
        splash.state = frame.rainSimulation.x;
        splashes[slot] = splash;
        return;
    }
}

[numthreads(64, 1, 1)]
void cs_rain_simulate(uint3 dispatchThread : SV_DispatchThreadID)
{
    uint index = dispatchThread.x;
    if (index >= R5_RAIN_DROP_COUNT)
        return;
    R5FrameData frame = frameData[0];
    float density = saturate(frame.rainColorAndDensity.a);
    bool rainActive = density > 0.0001 && frame.rainSimulation.y != 0u;
    uint activeDrops = rainActive ? min((uint)floor(
        0.01 * (1.0 + density * 99.0) * R5_RAIN_DROP_COUNT),
        R5_RAIN_DROP_COUNT) : 0u;

    if (index == 0u)
    {
        R5IndirectDraw streakCommand;
        streakCommand.vertexCount = 6u;
        streakCommand.instanceCount = activeDrops;
        streakCommand.firstVertex = 0u;
        streakCommand.firstInstance = 0u;
        streakCommands[0] = streakCommand;
        R5IndirectDraw splashCommand;
        splashCommand.vertexCount = 6u;
        splashCommand.instanceCount =
            rainActive ? R5_RAIN_SPLASH_COUNT : 0u;
        splashCommand.firstVertex = 0u;
        splashCommand.firstInstance = 0u;
        splashCommands[0] = splashCommand;
        streakCount[0] = activeDrops != 0u ? 1u : 0u;
        splashCount[0] = rainActive ? 1u : 0u;
    }

    float deltaTime = min(max(frame.timeAndFrame.y, 0.0), 0.05);
    R5RainDropRecord drop = drops[index];
    if (!rainActive)
    {
        drop.positionAndLifetime.w = 0.0;
        drop.directionAndState.w = 0.0;
        drops[index] = drop;
        return;
    }
    bool validDrop = drop.epoch == frame.rainSimulation.x &&
        drop.positionAndLifetime.w > 0.0 &&
        drop.positionAndLifetime.w <= 1.0 &&
        drop.previousAndSpeed.w >= 40.0 &&
        drop.previousAndSpeed.w <= 80.0 &&
        all(abs(drop.positionAndLifetime.xyz - frame.cameraPosition.xyz) < 128.0);
    if (!validDrop)
        r5_spawn_drop(index, frame, drop);
    drop.previousAndSpeed.xyz = drop.positionAndLifetime.xyz;
    drop.positionAndLifetime.xyz +=
        drop.directionAndState.xyz * drop.previousAndSpeed.w * deltaTime;
    drop.positionAndLifetime.w -= deltaTime;
    float2 horizontalOffset =
        drop.positionAndLifetime.xz - frame.cameraPosition.xz;
    if (dot(horizontalOffset, horizontalOffset) > 900.0)
        drop.positionAndLifetime.w = 0.0;
    float3 impactPosition;
    bool crossedSurface = false;
    if (r5_rain_impact(frame, drop.previousAndSpeed.xyz,
            drop.positionAndLifetime.xyz, impactPosition, crossedSurface))
    {
        drop.directionAndState.w = crossedSurface ? 2.0 : 0.0;
        drop.positionAndLifetime.xyz = crossedSurface ?
            impactPosition : drop.positionAndLifetime.xyz;
        drop.impactPosition = impactPosition;
        drop.positionAndLifetime.w = 0.0;
        if (crossedSurface)
            r5_request_splash(frame, drop, impactPosition);
    }
    drops[index] = drop;
}
