#ifndef XRAY_R5_WET_SURFACE_HLSL
#define XRAY_R5_WET_SURFACE_HLSL

#include "common/abi_types.hlsl"

// R4 rain_patch_normal.ps, rain_apply_normal.ps, and rain_apply_gloss.ps. R4
// changes its G-buffer in three passes; here the lighting does it on the way.

// Two of R4's four random offsets, from -1 to 1, for a texel of its 64x64 jitter
// textures, which repeat after a metre.
float4 r5_wet_jitter(int2 texel, uint set)
{
    uint2 cell = uint2(texel) & 63u;
    uint value = (cell.x | cell.y << 6 | set << 12) + 1u;
    value ^= value << 13;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    value ^= value >> 16;
    uint4 bytes = (value >> uint4(0u, 8u, 16u, 24u)) & 255u;
    return float4(bytes) / 127.5 - 1.0;
}

float4 r5_wet_offsets(float2 position, uint set)
{
    float2 coordinate = position * 64.0 - 0.5;
    int2 texel = int2(floor(coordinate));
    float2 blend = coordinate - floor(coordinate);
    return lerp(
        lerp(r5_wet_jitter(texel, set), r5_wet_jitter(texel + int2(1, 0), set), blend.x),
        lerp(r5_wet_jitter(texel + int2(0, 1), set), r5_wet_jitter(texel + int2(1, 1), set),
            blend.x),
        blend.y);
}

// The share of the open sky at a point, linear between texels. Rain falls
// everywhere outside the map, as in R4.
float r5_wet_tap(Texture2D<float> wetDepth, float3 coordinate)
{
    if (any(coordinate <= 0.0) || any(coordinate >= 1.0))
        return 1.0;
    uint width;
    uint height;
    wetDepth.GetDimensions(width, height);
    float2 texel = coordinate.xy * float2(width, height) - 0.5;
    int2 first = int2(floor(texel));
    int2 last = int2(width, height) - 1;
    float2 blend = texel - floor(texel);
    float4 blockers = float4(
        wetDepth.Load(int3(clamp(first, 0, last), 0)),
        wetDepth.Load(int3(clamp(first + int2(1, 0), 0, last), 0)),
        wetDepth.Load(int3(clamp(first + int2(0, 1), 0, last), 0)),
        wetDepth.Load(int3(clamp(first + int2(1, 1), 0, last), 0)));
    float4 open = coordinate.z <= blockers ? 1.0 : 0.0;
    return lerp(lerp(open.x, open.y, blend.x), lerp(open.z, open.w, blend.x), blend.y);
}

// R4 shadow_rain.
float r5_wet_shelter(R5FrameData frame, Texture2D<float> wetDepth,
    float3 worldPosition, float3 normal)
{
    float3 coordinate = mul(frame.wetViewProjection, float4(worldPosition, 1.0)).xyz;
    coordinate.xy = coordinate.xy * 0.5 + 0.5;
    coordinate.z -= frame.wetSurfaces.w;
    float2 position = worldPosition.xz + normal.xz * 0.02;
    float4 offsets0 = r5_wet_offsets(position, 0u) * frame.wetSurfaces.z;
    float4 offsets1 = r5_wet_offsets(position, 1u) * frame.wetSurfaces.z;
    return 0.25 * (
        r5_wet_tap(wetDepth, coordinate + float3(offsets0.xy, 0.0)) +
        r5_wet_tap(wetDepth, coordinate + float3(offsets0.zw, 0.0)) +
        r5_wet_tap(wetDepth, coordinate + float3(offsets1.xy, 0.0)) +
        r5_wet_tap(wetDepth, coordinate + float3(offsets1.zw, 0.0)));
}

// R4 GetNVNMap. The sixteen layers are the slices of a volume that plays once a
// second. It has a single mip level.
float3 r5_wet_splashes(Texture2DArray<float4> splashes, SamplerState wrapSampler,
    float2 uv, float2 uvDx, float2 uvDy, float time)
{
    float slice = frac(time) * 16.0 - 0.5;
    float first = floor(slice);
    float4 water = lerp(
        splashes.SampleGrad(wrapSampler, float3(uv, first < 0.0 ? 15.0 : first), uvDx, uvDy),
        splashes.SampleGrad(wrapSampler, float3(uv, first > 14.0 ? 0.0 : first + 1.0),
            uvDx, uvDy),
        slice - first) - 0.5;
    return float3(water.w * 6.0, 0.1, water.z * 6.0);
}

// R4 GetWaterNMap.
float3 r5_wet_flow(Texture2D<float4> flow, SamplerState wrapSampler,
    float2 uv, float2 uvDx, float2 uvDy)
{
    float4 water = flow.SampleGrad(wrapSampler, uv, uvDx, uvDy);
    return float3((water.x - 0.5) * 0.8, 0.1, (water.y - 0.5) * 0.8);
}

void r5_apply_wetness(R5FrameData frame, Texture2D<float> wetDepth,
    Texture2DArray<float4> splashes, Texture2D<float4> flow, SamplerState wrapSampler,
    float3 worldPosition, float3 worldDx, float3 worldDy,
    inout float3 albedo, inout float3 normal, inout float gloss)
{
    float density = frame.wetSurfaces.x;
    float viewDepth = mul(frame.viewProjection, float4(worldPosition, 1.0)).w;
    float attenuation = 1.0 - smoothstep(5.0, 25.0, viewDepth);
    float wetness = attenuation * attenuation * density *
        saturate(normal.y * 10.0 + 5.5);
    [branch]
    if (wetness > 0.0)
        wetness *= r5_wet_shelter(frame, wetDepth, worldPosition, normal);
    [branch]
    if (wetness <= 0.0)
        return;

    float time = frame.timeAndFrame.x;
    float up = max(0.0, normal.y);
    // Drops slide faster on steep surfaces, in ten steps.
    float slide = time * 0.03 * ceil(10.0 * (1.0 - up));
    float3 position = worldPosition * 0.5;
    float3 positionDx = worldDx * 0.5;
    float3 positionDy = worldDy * 0.5;
    float3 water = up * r5_wet_splashes(splashes, wrapSampler, worldPosition.xz,
        worldDx.xz * 0.125, worldDy.xz * 0.125, time);
    water += abs(normal.x) * r5_wet_flow(flow, wrapSampler,
        float2(position.z, position.y + slide), positionDx.zy, positionDy.zy).yxz;
    water += abs(normal.z) * r5_wet_flow(flow, wrapSampler,
        float2(position.x, position.y + slide), positionDx.xy, positionDy.xy).zxy;
    // Not on the weapon in the hands.
    water *= wetness * smoothstep(0.8, 0.9,
        distance(worldPosition, frame.cameraPosition.xyz));
    normal = normalize(normal + water);

    // R4 multiplies its G-buffer by the darkening, and adds the gloss. The
    // 8-bit target clamps both to 1, so nothing gets brighter.
    wetness *= dot(albedo, 0.33);
    albedo *= saturate(1.0 - sqrt(wetness) + density * 0.5);
    gloss = saturate(gloss + wetness);
}

#endif
