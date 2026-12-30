// Divides the picture into cells of a few pixels, for a compute shader with a thread for
// each cell. The user declares frameData and sceneDepth before this file, and
// materialSamplers if it needs the depths of whole cells.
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

#ifdef XRAY_R5_BINDING_materialSamplers
float r5_smallest(float4 values)
{
    return min(min(values.x, values.y), min(values.z, values.w));
}

// See r5_lit_position.
float r5_depth_of_hands(uint domain, float depth)
{
    float4 clip = mul(frameData[0].viewProjection,
        float4(r5_world_position(frameData[0], domain, 0.0, depth), 1.0));
    return clip.z / clip.w;
}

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

float4 r5_gather_depths(float2 uv)
{
    return sceneDepth.GatherRed(materialSamplers[XRAY_R5_SAMPLER_POINT_CLAMP], uv);
}

// The nearest and the farthest depth of a cell, as if the hands belonged to the world. The
// second one is 0 if the cell shows only the sky. The third one is 1 if it shows any sky.
float3 r5_cell_depths(R5Cell cell)
{
    float4 nearest = 1.0;
    float4 farthest = 0.0;
    float4 sky = 0.0;
    uint2 corner;
    // Four reads at a time wait for the texture unit only once.
    for (corner.y = cell.first.y; corner.y < cell.last.y; corner.y += 4u)
    {
        for (corner.x = cell.first.x; corner.x < cell.last.x; corner.x += 4u)
        {
            R5CellGathers gathers = r5_cell_gathers(cell, corner);
            [unroll]
            for (uint index = 0u; index < 4u; ++index)
            {
                float4 depths = r5_gather_depths(gathers.uv[index]);
                nearest = min(nearest, depths);
                sky = max(sky, depths);
                // The sky is at 1, and has no fraction.
                farthest = max(farthest, frac(depths));
            }
        }
    }
    float3 result = float3(r5_smallest(nearest), -r5_smallest(-farthest),
        r5_smallest(-sky) <= -1.0 ? 1.0 : 0.0);
    if (result.x > XRAY_R5_HUD_DEPTH_SCALE)
        return result;

    // The hands have a depth range of their own. x: nearest, y: farthest.
    float2 world = float2(1.0, 0.0);
    float2 hands = float2(1.0, 0.0);
    for (corner.y = cell.first.y; corner.y < cell.last.y; corner.y += 2u)
    {
        for (corner.x = cell.first.x; corner.x < cell.last.x; corner.x += 2u)
        {
            float4 depths = r5_gather_depths(
                (float2(corner) + 1.0) * frameData[0].resolutionAndInvResolution.zw);
            bool4 inHands = depths <= XRAY_R5_HUD_DEPTH_SCALE;
            world.x = min(world.x, r5_smallest(select(inHands, 1.0, depths)));
            world.y = max(world.y, -r5_smallest(-select(inHands, 0.0, frac(depths))));
            hands.x = min(hands.x, r5_smallest(depths));
            hands.y = max(hands.y, -r5_smallest(-select(inHands, depths, 0.0)));
        }
    }
    [unroll]
    for (uint domain = XRAY_R5_DRAW_DOMAIN_HUD; domain <= XRAY_R5_DRAW_DOMAIN_CAMERA_HUD;
         ++domain)
    {
        world.x = min(world.x, r5_depth_of_hands(domain, hands.x));
        world.y = max(world.y, r5_depth_of_hands(domain, hands.y));
    }
    return float3(world, result.z);
}
#endif

#endif
