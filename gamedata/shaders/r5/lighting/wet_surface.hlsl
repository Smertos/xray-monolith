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

// The depth of what stops the rain at a texel of the endless map. Rain falls everywhere
// outside the cells, as outside the map of R4.
float r5_wet_blocker(R5FrameData frame, Texture2D<float> wetDepth, int2 texel, int cellTexels)
{
    int2 cell = int2(floor(float2(texel) / float(cellTexels)));
    int2 place = cell & 3;
    if (any(cell < int2(frame.wetCells.xy)) || any(cell >= int2(frame.wetCells.xy) + 4) ||
        (uint(frame.wetCells.z) & (1u << uint(place.y * 4 + place.x))) == 0u)
        return 1.0;
    return wetDepth.Load(int3(place * cellTexels + texel - cell * cellTexels, 0));
}

// The share of the open sky at a point, linear between texels.
float r5_wet_tap(R5FrameData frame, Texture2D<float> wetDepth, float2 position, float depth)
{
    uint width;
    uint height;
    wetDepth.GetDimensions(width, height);
    int cellTexels = int(width) / 4;
    // The matrix maps a cell to -1 ... 1.
    float2 texel = position * (0.5 * frame.wetViewProjection[0][0] * float(cellTexels)) - 0.5;
    int2 first = int2(floor(texel));
    float2 blend = texel - floor(texel);
    float4 blockers = float4(
        r5_wet_blocker(frame, wetDepth, first, cellTexels),
        r5_wet_blocker(frame, wetDepth, first + int2(1, 0), cellTexels),
        r5_wet_blocker(frame, wetDepth, first + int2(0, 1), cellTexels),
        r5_wet_blocker(frame, wetDepth, first + int2(1, 1), cellTexels));
    float4 open = depth <= blockers ? 1.0 : 0.0;
    return lerp(lerp(open.x, open.y, blend.x), lerp(open.z, open.w, blend.x), blend.y);
}

// R4 shadow_rain.
float r5_wet_shelter(R5FrameData frame, Texture2D<float> wetDepth,
    float3 worldPosition, float3 normal)
{
    float depth = dot(frame.wetViewProjection[2], float4(worldPosition, 1.0)) -
        frame.wetSurfaces.w;
    float2 jitter = worldPosition.xz + normal.xz * 0.02;
    float4 offsets0 = r5_wet_offsets(jitter, 0u) * frame.wetSurfaces.z;
    float4 offsets1 = r5_wet_offsets(jitter, 1u) * frame.wetSurfaces.z;
    return 0.25 * (
        r5_wet_tap(frame, wetDepth, worldPosition.xz + offsets0.xy, depth) +
        r5_wet_tap(frame, wetDepth, worldPosition.xz + offsets0.zw, depth) +
        r5_wet_tap(frame, wetDepth, worldPosition.xz + offsets1.xy, depth) +
        r5_wet_tap(frame, wetDepth, worldPosition.xz + offsets1.zw, depth));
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
