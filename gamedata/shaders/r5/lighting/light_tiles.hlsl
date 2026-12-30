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

uint2 r5_light_tile_size(R5FrameData frame)
{
    return (uint2(frame.resolutionAndInvResolution.xy) + R5_LIGHT_TILES - 1u) / R5_LIGHT_TILES;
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
    float2 corners[4] = {rectangle.xy, rectangle.zy, rectangle.zw, rectangle.xw};
    // The far end is a thousand times the near plane away, because there the
    // corners of a tile lie far enough apart for a precise plane.
    float3 ends[4];
    uint corner;
    [unroll]
    for (corner = 0u; corner < 4u; ++corner)
        ends[corner] = r5_unproject(frame.inverseViewProjection, corners[corner], 0.999);
    R5TilePlanes planes;
    [unroll]
    for (corner = 0u; corner < 4u; ++corner)
    {
        float3 near = r5_unproject(frame.inverseViewProjection, corners[corner], 0.0);
        float3 normal = normalize(cross(ends[corner] - near,
            ends[(corner + 1u) & 3u] - ends[corner]));
        float offset = -dot(normal, ends[corner]);
        // The handedness of the projection decides where the normal points.
        planes.sides[corner] = float4(normal, offset) *
            (dot(normal, ends[(corner + 2u) & 3u]) + offset > 0.0 ? -1.0 : 1.0);
    }
    return planes;
}

#endif
