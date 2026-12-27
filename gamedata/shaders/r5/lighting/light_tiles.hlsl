#ifndef XRAY_R5_LIGHT_TILES_HLSL
#define XRAY_R5_LIGHT_TILES_HLSL

#include "common/abi_types.hlsl"

// The grid is the same for every resolution; the size of a tile is not.
static const uint2 R5_LIGHT_TILES = uint2(128u, 72u);

uint r5_light_count(R5FrameData frame)
{
    return min(frame.rendererSettings0.x, XRAY_R5_MAX_LIGHTS);
}

// The search costs as much as about ten lights at every pixel.
bool r5_has_light_tiles(uint lightCount)
{
    return lightCount > 16u;
}

uint2 r5_light_tile_size(R5FrameData frame)
{
    return (uint2(frame.resolutionAndInvResolution.xy) + R5_LIGHT_TILES - 1u) / R5_LIGHT_TILES;
}

uint r5_light_tile_index(uint2 tile)
{
    return tile.y * R5_LIGHT_TILES.x + tile.x;
}

// R4 attenuates over 95% of the range, linear in the square.
float r5_light_reach(R5LightRecord light)
{
    return light.positionAndRange.w * 0.95;
}

#endif
