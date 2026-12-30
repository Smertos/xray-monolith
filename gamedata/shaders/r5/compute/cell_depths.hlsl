// Finds the nearest and the farthest surface in each cell of the finished picture, for all
// passes that ask which part of the world the frame shows.
#include "common/abi_types.hlsl"
#include "lighting/light_tiles.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_sunShadowData StructuredBuffer<R5SunShadowData> sunShadowData;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
XRAY_R5_BINDING_cellDepths RWStructuredBuffer<R5CellDepths> cellDepths;
#include "compute/screen_cells.hlsl"

// See r5_lit_position.
float r5_depth_of_hands(uint domain, float depth)
{
    float4 clip = mul(frameData[0].viewProjection,
        float4(r5_world_position(frameData[0], domain, 0.0, depth), 1.0));
    return clip.z / clip.w;
}

R5CellDepths r5_cell_depths(R5Cell cell)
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
    R5CellDepths result;
    result.nearest = r5_smallest(nearest);
    result.farthest = -r5_smallest(-farthest);
    result.sky = r5_smallest(-sky) <= -1.0 ? 1.0 : 0.0;
    if (result.nearest > XRAY_R5_HUD_DEPTH_SCALE)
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
    result.nearest = world.x;
    result.farthest = world.y;
    return result;
}

[numthreads(64, 1, 1)]
void cs_cell_depths(uint3 dispatchThread : SV_DispatchThreadID)
{
    // Only the sun and the lamps ask.
    if (sunShadowData[0].settings.x == 0u && r5_light_count(frameData[0]) == 0u)
        return;
    cellDepths[r5_cell_index(r5_cell_place(dispatchThread.x))] =
        r5_cell_depths(r5_cell(dispatchThread.x));
}
