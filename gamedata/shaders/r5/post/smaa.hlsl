// Port of the parts of SMAA that R4 uses (smaa.h, pp_smaa_ed.ps, pp_smaa_bc.ps).
//
// Copyright (C) 2013 Jorge Jimenez (jorge@iryoku.com)
// Copyright (C) 2013 Jose I. Echevarria (joseignacioechevarria@gmail.com)
// Copyright (C) 2013 Belen Masia (bmasia@unizar.es)
// Copyright (C) 2013 Fernando Navarro (fernandn@microsoft.com)
// Copyright (C) 2013 Diego Gutierrez (diegog@unizar.es)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// this software and associated documentation files (the "Software"), to deal in
// the Software without restriction, including without limitation the rights to
// use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
// of the Software, and to permit persons to whom the Software is furnished to
// do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software. As clarification, there
// is no requirement that the copyright notice and permission be included in
// binary distributions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
#ifdef XRAY_R5_BINDING_sceneColor
XRAY_R5_BINDING_sceneColor Texture2D<float4> sceneColor;
#endif
#ifdef XRAY_R5_BINDING_areaTexture
XRAY_R5_BINDING_edges Texture2D<float4> edges;
XRAY_R5_BINDING_weights [[vk::image_format("rgba8")]] RWTexture2D<float4> weights;
XRAY_R5_BINDING_areaTexture Texture2D<float4> areaTexture;
XRAY_R5_BINDING_searchTexture Texture2D<float4> searchTexture;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
#endif

struct R5SmaaPreset
{
    float threshold;
    float searchSteps;
    // 0 also switches corner detection off.
    float diagonalSteps;
};

// The presets low to ultra behind r2_smaa.
R5SmaaPreset r5_smaa_preset(uint quality)
{
    R5SmaaPreset preset;
    preset.threshold = quality <= 1u ? 0.15 : quality <= 3u ? 0.1 : 0.05;
    preset.searchSteps = float(2u << min(quality, 4u));
    preset.diagonalSteps = quality <= 2u ? 0.0 : quality == 3u ? 8.0 : 16.0;
    return preset;
}

struct R5FullscreenOutput
{
    float4 position : SV_Position;
};

// With r2_smaa off no pixel is drawn, and the passes only clear their images.
R5FullscreenOutput vs_smaa(uint vertex : SV_VertexID)
{
    R5FullscreenOutput output;
    output.position = float4(vertex == 2 ? 3.0 : -1.0,
        vertex == 1 ? 3.0 : -1.0, 0.0, 1.0);
    if (frameData[0].rendererSettings1.x == 0u)
        output.position = float4(2.0, 2.0, 2.0, 1.0);
    return output;
}

#ifdef XRAY_R5_COLOR_OUTPUT_edges
float r5_smaa_delta(float3 color, int2 pixel)
{
    int2 last = int2(frameData[0].resolutionAndInvResolution.xy) - 1;
    float3 delta = abs(color -
        sceneColor.Load(int3(clamp(pixel, int2(0, 0), last), 0)).rgb);
    return max(max(delta.r, delta.g), delta.b);
}

struct R5SmaaEdgeOutput
{
    XRAY_R5_COLOR_OUTPUT_edges float4 edges : SV_Target0;
    // The pass clears this image, and cs_weights writes the pixels with an edge.
    XRAY_R5_COLOR_OUTPUT_weights float4 weights : SV_Target1;
};

// SMAAColorEdgeDetectionPS: the left and the top edge of each pixel.
R5SmaaEdgeOutput ps_edges(R5FullscreenOutput input)
{
    int2 last = int2(frameData[0].resolutionAndInvResolution.xy) - 1;
    int2 pixel = int2(input.position.xy);
    float3 color = sceneColor.Load(int3(pixel, 0)).rgb;
    float2 delta = float2(r5_smaa_delta(color, pixel - int2(1, 0)),
        r5_smaa_delta(color, pixel - int2(0, 1)));
    float2 found = step(
        r5_smaa_preset(frameData[0].rendererSettings1.x).threshold, delta);
    if (dot(found, 1.0) == 0.0)
        discard;

    // An edge beside one that is twice as strong is not visible.
    float3 left = sceneColor.Load(
        int3(clamp(pixel - int2(1, 0), int2(0, 0), last), 0)).rgb;
    float3 top = sceneColor.Load(
        int3(clamp(pixel - int2(0, 1), int2(0, 0), last), 0)).rgb;
    float2 strongest = max(delta, max(
        float2(r5_smaa_delta(color, pixel + int2(1, 0)),
            r5_smaa_delta(color, pixel + int2(0, 1))),
        float2(r5_smaa_delta(left, pixel - int2(2, 0)),
            r5_smaa_delta(top, pixel - int2(0, 2)))));
    found *= step(max(strongest.x, strongest.y), 2.0 * delta);

    R5SmaaEdgeOutput output;
    output.edges = float4(found, 0.0, 0.0);
    output.weights = 0.0;
    return output;
}
#endif

#ifdef XRAY_R5_BINDING_areaTexture
float2 r5_smaa_texel()
{
    return frameData[0].resolutionAndInvResolution.zw;
}

// Bilinear, as most reads of the edges combine two or four pixels.
float2 r5_smaa_edges(float2 uv)
{
    return edges.SampleLevel(
        materialSamplers[XRAY_R5_SAMPLER_CLAMP], uv, 0.0).rg;
}

float2 r5_smaa_edges(float2 uv, float2 offset)
{
    return r5_smaa_edges(uv + offset * r5_smaa_texel());
}

float2 r5_smaa_area(float2 texel)
{
    return areaTexture.SampleLevel(materialSamplers[XRAY_R5_SAMPLER_CLAMP],
        (texel + 0.5) / float2(160.0, 560.0), 0.0).rg;
}

// Separates two edges that one bilinear read has mixed.
float2 r5_smaa_decode_diagonal(float2 e)
{
    e.x *= abs(5.0 * e.x - 3.75);
    return round(e);
}

// Returns the reach of the line and whether the line went on until there.
float2 r5_smaa_search_diagonal(float2 uv, float2 direction, bool decode,
    out float2 e)
{
    float limit = r5_smaa_preset(
        frameData[0].rendererSettings1.x).diagonalSteps - 1.0;
    float reach = -1.0;
    float open = 1.0;
    e = 0.0;
    if (decode)
        uv.x += 0.25 * r5_smaa_texel().x;
    [loop]
    while (reach < limit && open > 0.9)
    {
        uv += direction * r5_smaa_texel();
        reach += 1.0;
        e = r5_smaa_edges(uv);
        if (decode)
            e = r5_smaa_decode_diagonal(e);
        open = dot(e, 0.5);
    }
    return float2(reach, open);
}

float2 r5_smaa_diagonal_area(float2 reach, float2 crossing)
{
    return r5_smaa_area(float2(80.0, 0.0) + 20.0 * crossing + reach);
}

float2 r5_smaa_diagonal_weights(float2 uv, float2 e)
{
    float2 weights = 0.0;
    float2 end;
    float2 first = 0.0;
    float2 second;

    // Lines from the bottom left to the top right.
    if (e.x > 0.0)
    {
        first = r5_smaa_search_diagonal(uv, float2(-1.0, 1.0), false, end);
        first.x += float(end.y > 0.9);
    }
    second = r5_smaa_search_diagonal(uv, float2(1.0, -1.0), false, end);
    [branch]
    if (first.x + second.x > 2.0)
    {
        float2 c0 = r5_smaa_decode_diagonal(r5_smaa_edges(
            uv, float2(-first.x + 0.25, first.x) + float2(-1.0, 0.0)));
        float2 c1 = r5_smaa_decode_diagonal(r5_smaa_edges(
            uv, float2(second.x, -second.x - 0.25) + float2(1.0, 0.0)));
        // Exchanged on purpose: the first counts twice.
        float2 crossing = float2(2.0 * c0.y + c0.x, 2.0 * c1.y + c1.x);
        crossing *= 1.0 - step(0.9, float2(first.y, second.y));
        weights += r5_smaa_diagonal_area(
            float2(first.x, second.x), crossing);
    }

    // Lines from the top left to the bottom right.
    first = r5_smaa_search_diagonal(uv, float2(-1.0, -1.0), true, end);
    second = 0.0;
    if (r5_smaa_edges(uv, float2(1.0, 0.0)).x > 0.0)
    {
        second = r5_smaa_search_diagonal(uv, float2(1.0, 1.0), true, end);
        second.x += float(end.y > 0.9);
    }
    [branch]
    if (first.x + second.x > 2.0)
    {
        float2 start = float2(-first.x, -first.x);
        float2 stop = float2(second.x, second.x);
        float4 c;
        c.x = r5_smaa_edges(uv, start + float2(-1.0, 0.0)).y;
        c.y = r5_smaa_edges(uv, start + float2(0.0, -1.0)).x;
        c.zw = r5_smaa_edges(uv, stop + float2(1.0, 0.0)).yx;
        float2 crossing = 2.0 * c.xz + c.yw;
        crossing *= 1.0 - step(0.9, float2(first.y, second.y));
        weights += r5_smaa_diagonal_area(
            float2(first.x, second.x), crossing).yx;
    }
    return weights;
}

// How far the last read of a search went past the end of the line.
float r5_smaa_search_length(float2 e, float side)
{
    float2 texel = float2(32.0 * e.x + 66.0 * side + 0.5, 32.5 - 32.0 * e.y);
    float packedLength = searchTexture.SampleLevel(
        materialSamplers[XRAY_R5_SAMPLER_CLAMP],
        texel / float2(64.0, 16.0), 0.0).r;
    return 3.25 - (255.0 / 127.0) * packedLength;
}

// Follows a line in steps of two pixels to its end. The reads lie between
// pixels, so each tells four edges apart.
float r5_smaa_search(float2 uv, float2 direction, bool horizontal)
{
    float2 e = horizontal ? float2(0.0, 1.0) : float2(1.0, 0.0);
    float steps = r5_smaa_preset(
        frameData[0].rendererSettings1.x).searchSteps;
    float2 texel = r5_smaa_texel();
    [loop]
    for (float index = 0.0; index < steps; index += 1.0)
    {
        float along = horizontal ? e.y : e.x;
        float across = horizontal ? e.x : e.y;
        if (!(along > 0.8281 && across == 0.0))
            break;
        e = r5_smaa_edges(uv);
        uv += 2.0 * direction * texel;
    }
    float side = direction.x + direction.y > 0.0 ? 0.5 : 0.0;
    uv -= direction * texel *
        r5_smaa_search_length(horizontal ? e : e.yx, side);
    return horizontal ? uv.x : uv.y;
}

float2 r5_smaa_line_area(float2 reach, float2 crossing)
{
    return r5_smaa_area(16.0 * round(4.0 * crossing) + sqrt(reach));
}

// The rounding of SMAADetectHorizontalCornerPattern and the vertical one: a line ends at the
// nearer corner.
float2 r5_smaa_rounding(float2 reach)
{
    float2 near = step(reach.xy, reach.yx);
    return 0.75 * near / (near.x + near.y);
}

// The weights of an edge at the top. "found" tells whether a diagonal covers it, and with it
// the left edge.
float2 r5_smaa_top_weights(float2 pixel, float2 e, bool detailed, out bool found)
{
    float2 texel = r5_smaa_texel();
    float2 uv = pixel * texel;
    float2 result = 0.0;
    [branch]
    if (detailed)
        result = r5_smaa_diagonal_weights(uv, e);
    found = result.x != -result.y;
    [branch]
    if (found)
        return result;
    float left = r5_smaa_search(
        uv + float2(-0.25, -0.125) * texel, float2(-1.0, 0.0), true);
    float right = r5_smaa_search(
        uv + float2(1.25, -0.125) * texel, float2(1.0, 0.0), true);
    float2 reach = abs(round(
        float2(left, right) * frameData[0].resolutionAndInvResolution.x - pixel.x));
    float y = uv.y - 0.25 * texel.y;
    float2 crossing = float2(r5_smaa_edges(float2(left, y)).x,
        r5_smaa_edges(float2(right, y), float2(1.0, 0.0)).x);
    result = r5_smaa_line_area(reach, crossing);
    [branch]
    if (detailed)
    {
        // Keeps corners sharp.
        float2 rounding = r5_smaa_rounding(reach);
        float2 start = float2(left, uv.y);
        float2 stop = float2(right, uv.y);
        result *= saturate(1.0 - float2(
            rounding.x * r5_smaa_edges(start, float2(0.0, 1.0)).x +
            rounding.y * r5_smaa_edges(stop, float2(1.0, 1.0)).x,
            rounding.x * r5_smaa_edges(start, float2(0.0, -2.0)).x +
            rounding.y * r5_smaa_edges(stop, float2(1.0, -2.0)).x));
    }
    return result;
}

// The weights of an edge at the left.
float2 r5_smaa_left_weights(float2 pixel, bool detailed)
{
    float2 texel = r5_smaa_texel();
    float2 uv = pixel * texel;
    float top = r5_smaa_search(
        uv + float2(-0.125, -0.25) * texel, float2(0.0, -1.0), false);
    float bottom = r5_smaa_search(
        uv + float2(-0.125, 1.25) * texel, float2(0.0, 1.0), false);
    float2 reach = abs(round(
        float2(top, bottom) * frameData[0].resolutionAndInvResolution.y - pixel.y));
    float x = uv.x - 0.25 * texel.x;
    float2 crossing = float2(r5_smaa_edges(float2(x, top)).y,
        r5_smaa_edges(float2(x, bottom), float2(0.0, 1.0)).y);
    float2 result = r5_smaa_line_area(reach, crossing);
    [branch]
    if (detailed)
    {
        float2 rounding = r5_smaa_rounding(reach);
        float2 start = float2(uv.x, top);
        float2 stop = float2(uv.x, bottom);
        result *= saturate(1.0 - float2(
            rounding.x * r5_smaa_edges(start, float2(1.0, 0.0)).y +
            rounding.y * r5_smaa_edges(stop, float2(1.0, 1.0)).y,
            rounding.x * r5_smaa_edges(start, float2(-2.0, 0.0)).y +
            rounding.y * r5_smaa_edges(stop, float2(-2.0, 1.0)).y));
    }
    return result;
}

// A group of 16x16 pixels lists its edges first, because only a fifth of the pixels has one,
// and rarely in both directions. Without lists, most lanes of a GPU thread would wait for
// the search of another. An entry holds the place of its pixel in the group.
static const uint R5_SMAA_THREADS = 64u;
groupshared uint listCounts[2];
groupshared uint topList[256];
groupshared uint leftList[256];
groupshared float2 topWeights[256];
// In topList, the pixel has a left edge as well. In leftList, topWeights holds its share.
static const uint R5_SMAA_BOTH = 256u;

// Where the entries of each lane begin in a list.
uint r5_smaa_place(uint list, uint count)
{
    uint all = WaveActiveSum(count);
    uint first = 0u;
    [branch]
    if (all != 0u && WaveIsFirstLane())
        InterlockedAdd(listCounts[list], all, first);
    return WaveReadLaneFirst(first) + WavePrefixSum(count);
}

// SMAABlendingWeightCalculationPS.
[numthreads(64, 1, 1)]
void cs_weights(uint3 group : SV_GroupID, uint thread : SV_GroupIndex)
{
    float2 first = float2(group.xy * 16u);
    if (thread < 2u)
        listCounts[thread] = 0u;
    GroupMemoryBarrierWithGroupSync();

    // Each thread looks at four pixels: the bottom left one, then against the clock.
    const uint4 inQuad = uint4(16u, 17u, 1u, 0u);
    uint quad = (thread & 7u) * 2u + (thread >> 3u) * 32u;
    float2 corner = (first + float2(quad & 15u, quad >> 4u) + 1.0) * r5_smaa_texel();
    SamplerState pointClamp = materialSamplers[XRAY_R5_SAMPLER_POINT_CLAMP];
    // Beyond the frame the sampler repeats the last pixels. They need no search.
    uint2 rest = uint2(frameData[0].resolutionAndInvResolution.xy) - group.xy * 16u;
    uint4 inside = uint4(and((quad & 15u) + uint4(0u, 1u, 1u, 0u) < rest.x,
        (quad >> 4u) + uint4(1u, 1u, 0u, 0u) < rest.y));
    uint4 left = uint4(edges.GatherRed(pointClamp, corner) + 0.5) & inside;
    uint4 top = uint4(edges.GatherGreen(pointClamp, corner) + 0.5) & inside;
    uint4 onlyLeft = left & ~top;
    uint topPlace = r5_smaa_place(0u, dot(top, 1u));
    uint leftPlace = r5_smaa_place(1u, dot(onlyLeft, 1u));
    uint index;
    [unroll]
    for (index = 0u; index < 4u; ++index)
    {
        if (top[index] != 0u)
            topList[topPlace] = quad + inQuad[index] + left[index] * R5_SMAA_BOTH;
        topPlace += top[index];
        if (onlyLeft[index] != 0u)
            leftList[leftPlace] = quad + inQuad[index];
        leftPlace += onlyLeft[index];
    }
    GroupMemoryBarrierWithGroupSync();

    bool detailed = r5_smaa_preset(
        frameData[0].rendererSettings1.x).diagonalSteps > 0.0;
    uint count = listCounts[0];
    // The counter of the other list moves on in this loop, and nobody reads that list yet.
    [loop]
    for (index = thread; WaveActiveAnyTrue(index < count); index += R5_SMAA_THREADS)
    {
        bool alsoLeft = false;
        uint entry = 0u;
        [branch]
        if (index < count)
        {
            entry = topList[index];
            float2 pixel = first + float2(entry & 15u, (entry >> 4u) & 15u);
            bool found;
            float2 result = r5_smaa_top_weights(
                pixel + 0.5, float2(entry / R5_SMAA_BOTH, 1.0), detailed, found);
            alsoLeft = entry >= R5_SMAA_BOTH && !found;
            if (alsoLeft)
                topWeights[entry & 255u] = result;
            else
                weights[uint2(pixel)] = float4(result, 0.0, 0.0);
        }
        uint place = r5_smaa_place(1u, uint(alsoLeft));
        if (alsoLeft)
            leftList[place] = entry;
    }
    GroupMemoryBarrierWithGroupSync();

    count = listCounts[1];
    [loop]
    for (index = thread; index < count; index += R5_SMAA_THREADS)
    {
        uint entry = leftList[index];
        float2 pixel = first + float2(entry & 15u, (entry >> 4u) & 15u);
        float2 above = 0.0;
        if (entry >= R5_SMAA_BOTH)
            above = topWeights[entry & 255u];
        weights[uint2(pixel)] = float4(above, r5_smaa_left_weights(pixel + 0.5, detailed));
    }
}
#endif
