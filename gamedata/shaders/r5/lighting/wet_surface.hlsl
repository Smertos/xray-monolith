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

// The share of the open sky at a texel of the endless map, linear between texels.
float r5_wet_tap(R5FrameData frame, Texture2D<float> wetDepth, SamplerState pointClamp,
    float2 texel, int cellTexels, float depth, bool whole)
{
    int2 first = int2(floor(texel));
    float2 blend = texel - floor(texel);
    float4 blockers;
    [branch]
    if (whole)
    {
        // The middle of four texels, so that rounding cannot choose others.
        int size = cellTexels * 4;
        blockers = wetDepth.GatherRed(pointClamp,
            (float2(first & (size - 1)) + 1.0) / float(size)).wzxy;
    }
    else
    {
        blockers = 1.0;
        [loop]
        for (int corner = 0; corner < 4; ++corner)
            blockers[corner] = r5_wet_blocker(
                frame, wetDepth, first + int2(corner & 1, corner >> 1), cellTexels);
    }
    float4 open = depth <= blockers ? 1.0 : 0.0;
    return lerp(lerp(open.x, open.y, blend.x), lerp(open.z, open.w, blend.x), blend.y);
}

// R4 shadow_rain.
float r5_wet_shelter(R5FrameData frame, Texture2D<float> wetDepth, SamplerState pointClamp,
    SamplerComparisonState compare, float3 worldPosition, float3 normal)
{
    uint width;
    uint height;
    wetDepth.GetDimensions(width, height);
    int cellTexels = int(width) / 4;
    // The matrix maps a cell to -1 ... 1.
    float scale = 0.5 * frame.wetViewProjection[0][0] * float(cellTexels);
    float2 middle = worldPosition.xz * scale - 0.5;
    float blur = frame.wetSurfaces.z * scale;
    // The place of a texel is its number modulo the size of the map. Four neighbors come
    // from one read if all that the taps can reach is drawn, and does not cross the edge.
    int2 low = int2(floor(middle - blur));
    int2 high = int2(floor(middle + blur)) + 1;
    int2 cells = int2(frame.wetCells.xy) * cellTexels;
    bool whole = uint(frame.wetCells.z) == 0xffffu &&
        all(low >= cells) && all(high < cells + int(width)) &&
        all((low & ~(int(width) - 1)) == (high & ~(int(width) - 1)));
    float depth = dot(frame.wetViewProjection[2], float4(worldPosition, 1.0)) -
        frame.wetSurfaces.w;
    // Most ground lies in the open, or under a roof. If the taps can reach at most 6x6
    // texels, nine comparisons of four tell, and the taps are not needed.
    [branch]
    if (whole && blur <= 2.0)
    {
        float2 corner = float2(low & (int(width) - 1)) + 1.0;
        float all = 0.0;
        [unroll]
        for (int part = 0; part < 9; ++part)
        {
            all += wetDepth.SampleCmpLevelZero(compare,
                (corner + 2.0 * float2(part % 3, part / 3)) / float(width), depth);
        }
        [branch]
        if (all < 0.01 || all > 8.99)
            return all < 0.01 ? 0.0 : 1.0;
    }
    float2 jitter = worldPosition.xz + normal.xz * 0.02;
    // Loops need fewer registers at once; see r5_local_light.
    float open = 0.0;
    [loop]
    for (uint set = 0u; set < 2u; ++set)
    {
        float4 offsets = r5_wet_offsets(jitter, set) * blur;
        [loop]
        for (uint tap = 0u; tap < 2u; ++tap)
            open += r5_wet_tap(frame, wetDepth, pointClamp,
                middle + (tap == 0u ? offsets.xy : offsets.zw), cellTexels, depth, whole);
    }
    return 0.25 * open;
}

// R4 GetNVNMap. The sixteen layers are the slices of a volume that plays once a
// second. It has a single mip level.
float3 r5_wet_splashes(Texture2DArray<float4> splashes, SamplerState wrapSampler,
    float2 uv, float time)
{
    float slice = frac(time) * 16.0 - 0.5;
    float first = floor(slice);
    float4 water = lerp(
        splashes.SampleLevel(wrapSampler, float3(uv, first < 0.0 ? 15.0 : first), 0.0),
        splashes.SampleLevel(wrapSampler, float3(uv, first > 14.0 ? 0.0 : first + 1.0), 0.0),
        slice - first) - 0.5;
    return float3(water.w * 6.0, 0.1, water.z * 6.0);
}

// The mip level of a texture where the coordinates change by "dx" and "dy" from pixel to
// pixel. SampleGrad finds the same one without anisotropy, but at a quarter of the rate.
float r5_wet_level(float size, float2 dx, float2 dy)
{
    return 0.5 * log2(size * size * max(dot(dx, dx), dot(dy, dy)));
}

// R4 GetWaterNMap.
float3 r5_wet_flow(Texture2D<float4> flow, SamplerState wrapSampler, float2 uv, float level)
{
    float4 water = flow.SampleLevel(wrapSampler, uv, level);
    return float3((water.x - 0.5) * 0.8, 0.1, (water.y - 0.5) * 0.8);
}

// Changes the normal, and returns a factor for the albedo and what to add to the gloss.
void r5_apply_wetness(R5FrameData frame, Texture2D<float> wetDepth,
    Texture2DArray<float4> splashes, Texture2D<float4> flow, SamplerState wrapSampler,
    SamplerState pointClamp, SamplerComparisonState compare,
    float3 worldPosition, float3 worldDx, float3 worldDy,
    Texture2D<float4> gbufferAlbedo, int2 pixel, inout float3 normal,
    out float darkening, out float addedGloss)
{
    darkening = 1.0;
    addedGloss = 0.0;
    float density = frame.wetSurfaces.x;
    float viewDepth = mul(frame.viewProjection, float4(worldPosition, 1.0)).w;
    float attenuation = 1.0 - smoothstep(5.0, 25.0, viewDepth);
    float wetness = attenuation * attenuation * density *
        saturate(normal.y * 10.0 + 5.5);
    [branch]
    if (wetness > 0.0)
        {
        wetness *= r5_wet_shelter(
            frame, wetDepth, pointClamp, compare, worldPosition, normal);
    }
    [branch]
    if (wetness <= 0.0)
        return;

    // Not on the weapon in the hands.
    float strength = wetness * smoothstep(0.8, 0.9,
        distance(worldPosition, frame.cameraPosition.xyz));
    [branch]
    if (strength > 0.0)
    {
        float time = frame.timeAndFrame.x;
        float up = max(0.0, normal.y);
        // Drops slide faster on steep surfaces, in ten steps.
        float slide = time * 0.03 * ceil(10.0 * (1.0 - up));
        float3 position = worldPosition * 0.5;
        float3 positionDx = worldDx * 0.5;
        float3 positionDy = worldDy * 0.5;
        float2 size;
        flow.GetDimensions(size.x, size.y);
        float3 water = up * r5_wet_splashes(splashes, wrapSampler, worldPosition.xz, time);
        water += abs(normal.x) * r5_wet_flow(flow, wrapSampler,
            float2(position.z, position.y + slide),
            r5_wet_level(size.x, positionDx.zy, positionDy.zy)).yxz;
        water += abs(normal.z) * r5_wet_flow(flow, wrapSampler,
            float2(position.x, position.y + slide),
            r5_wet_level(size.x, positionDx.xy, positionDy.xy)).zxy;
        normal = normalize(normal + water * strength);
    }

    // R4 multiplies its G-buffer by the darkening, and adds the gloss. The
    // 8-bit target clamps both to 1, so nothing gets brighter.
    addedGloss = wetness * dot(gbufferAlbedo.Load(int3(pixel, 0)).rgb, 0.33);
    darkening = saturate(1.0 - sqrt(addedGloss) + density * 0.5);
}

#endif
