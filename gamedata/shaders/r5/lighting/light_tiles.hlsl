#ifndef XRAY_R5_LIGHT_TILES_HLSL
#define XRAY_R5_LIGHT_TILES_HLSL

#include "common/abi_types.hlsl"

// The grid is the same for every resolution; the size of a tile is not.
static const uint2 R5_LIGHT_TILES = uint2(128u, 72u);

uint r5_light_count(R5FrameData frame)
{
    return min(frame.rendererSettings0.x, XRAY_R5_MAX_LIGHTS);
}

// The search costs as much as one or two lights that every pixel asks in vain.
bool r5_has_light_tiles(uint lightCount)
{
    return lightCount > 2u;
}

// A tile covers 2x2 cells of screen_cells.hlsl.
uint2 r5_light_tile_size(R5FrameData frame)
{
    const uint2 cells = 2u * R5_LIGHT_TILES;
    return (uint2(frame.resolutionAndInvResolution.xy) + cells - 1u) / cells * 2u;
}

uint r5_light_tile_index(uint2 tile)
{
    return tile.y * R5_LIGHT_TILES.x + tile.x;
}

// R4 attenuates over 95% of the range, linear in the square.
float r5_light_reach(float range) { return range * 0.95; }
float r5_light_reach(R5LightRecord light) { return r5_light_reach(light.positionAndRange.w); }

// The planes through the edges of a tile. They face away from it.
struct R5TilePlanes
{
    float4 sides[4];
};

R5TilePlanes r5_tile_planes(R5FrameData frame, float2 first, float2 last)
{
    float4 rectangle = float4(first, last) *
        frame.resolutionAndInvResolution.zwzw * 2.0 - 1.0;
    // In clip space the sides are x = w * left and so on.
    float4x4 view = frame.viewProjection;
    R5TilePlanes planes;
    planes.sides[0] = view[3] * rectangle.x - view[0];
    planes.sides[1] = view[0] - view[3] * rectangle.z;
    planes.sides[2] = view[3] * rectangle.y - view[1];
    planes.sides[3] = view[1] - view[3] * rectangle.w;
    [unroll]
    for (uint side = 0u; side < 4u; ++side)
        planes.sides[side] /= length(planes.sides[side].xyz);
    return planes;
}

#endif
