// Divides the picture into cells of a few pixels, for a compute shader with a thread for
// each cell. The user declares frameData before this file, and materialSamplers and
// sceneDepth if it gathers whole cells.
#ifndef XRAY_R5_SCREEN_CELLS_HLSL
#define XRAY_R5_SCREEN_CELLS_HLSL

static const uint2 R5_CELLS = uint2(256u, 144u);

struct R5Cell
{
    uint2 first;
    uint2 last;
};

// A group covers 8x8 cells.
uint2 r5_cell_place(uint thread)
{
    uint group = thread / 64u;
    uint member = thread % 64u;
    uint2 groups = R5_CELLS / 8u;
    return uint2(group % groups.x, group / groups.x) * 8u + uint2(member % 8u, member / 8u);
}

uint r5_cell_index(uint2 place)
{
    return place.y * R5_CELLS.x + place.x;
}

// In pixels.
uint2 r5_cell_size(uint2 resolution)
{
    return (resolution + R5_CELLS - 1u) / R5_CELLS;
}

R5Cell r5_cell(uint thread)
{
    uint2 cell = r5_cell_place(thread);
    uint2 resolution = uint2(frameData[0].resolutionAndInvResolution.xy);
    uint2 size = r5_cell_size(resolution);
    R5Cell result;
    result.first = min(cell * size, resolution);
    result.last = min(result.first + size, resolution);
    return result;
}

float r5_smallest(float4 values)
{
    return min(min(values.x, values.y), min(values.z, values.w));
}

#ifdef XRAY_R5_BINDING_materialSamplers
// Where the four gathers of the 4x4 pixels at "corner" read. Beyond the end of a cell they
// read its last pixels again.
struct R5CellGathers
{
    float2 uv[4];
};

R5CellGathers r5_cell_gathers(R5Cell cell, uint2 corner)
{
    float2 texel = frameData[0].resolutionAndInvResolution.zw;
    float2 first = (float2(corner) + 1.0) * texel;
    float2 second = (float2(min(corner + 2u, max(cell.last, 2u) - 2u)) + 1.0) * texel;
    R5CellGathers gathers;
    gathers.uv[0] = first;
    gathers.uv[1] = float2(second.x, first.y);
    gathers.uv[2] = float2(first.x, second.y);
    gathers.uv[3] = second;
    return gathers;
}

#ifdef XRAY_R5_BINDING_sceneDepth
float4 r5_gather_depths(float2 uv)
{
    return sceneDepth.GatherRed(materialSamplers[XRAY_R5_SAMPLER_POINT_CLAMP], uv);
}
#endif
#endif

#endif
