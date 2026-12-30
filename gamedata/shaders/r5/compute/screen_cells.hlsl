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
R5Cell r5_cell(uint thread)
{
    uint group = thread / 64u;
    uint member = thread % 64u;
    uint2 groups = R5_CELLS / 8u;
    uint2 cell = uint2(group % groups.x, group / groups.x) * 8u + uint2(member % 8u, member / 8u);
    uint2 resolution = uint2(frameData[0].resolutionAndInvResolution.xy);
    uint2 size = (resolution + R5_CELLS - 1u) / R5_CELLS;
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

// The nearest and the farthest depth of a cell, as if the hands belonged to the world. The
// second one is 0 if the cell shows only the sky. The third one is 1 if it shows any sky.
float3 r5_cell_depths(R5Cell cell)
{
    // x: nearest, y: one minus the farthest. The hands have a depth range of their own.
    float2 world = 1.0;
    float2 hands = 1.0;
    float anySky = 0.0;
    float2 texel = frameData[0].resolutionAndInvResolution.zw;
    for (uint y = cell.first.y; y < cell.last.y; y += 2u)
    {
        for (uint x = cell.first.x; x < cell.last.x; x += 2u)
        {
            float4 depths = sceneDepth.GatherRed(
                materialSamplers[XRAY_R5_SAMPLER_POINT_CLAMP], (float2(x, y) + 1.0) * texel);
            float4 inHands = step(depths, XRAY_R5_HUD_DEPTH_SCALE);
            // The sky is at 1 and changes nothing.
            float4 sky = step(1.0, depths);
            anySky = max(anySky, dot(sky, 1.0));
            world = min(world, float2(r5_smallest(max(depths, inHands)),
                r5_smallest(max(1.0 - depths, max(inHands, sky)))));
            hands = min(hands, float2(r5_smallest(max(depths, 1.0 - inHands)),
                r5_smallest(max(1.0 - depths, 1.0 - inHands))));
        }
    }
    float2 range = float2(world.x, 1.0 - world.y);
    if (hands.x < 1.0)
    {
        [unroll]
        for (uint domain = XRAY_R5_DRAW_DOMAIN_HUD; domain <= XRAY_R5_DRAW_DOMAIN_CAMERA_HUD;
             ++domain)
        {
            range.x = min(range.x, r5_depth_of_hands(domain, hands.x));
            range.y = max(range.y, r5_depth_of_hands(domain, 1.0 - hands.y));
        }
    }
    return float3(range, min(anySky, 1.0));
}
#endif

#endif
