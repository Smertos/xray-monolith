#include "common/abi_types.hlsl"
#include "common/view_ray.hlsl"
#include "lighting/light_tiles.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_lights StructuredBuffer<R5LightRecord> lights;
XRAY_R5_BINDING_localShadows StructuredBuffer<R5LocalShadowRecord> localShadows;
XRAY_R5_BINDING_cellDepths StructuredBuffer<R5CellDepths> cellDepths;
XRAY_R5_BINDING_lightTiles RWStructuredBuffer<R5LightTile> lightTiles;
#include "compute/screen_cells.hlsl"

// Shells around the camera that grow by a third, from 0.25 m to 1.7 km. A tile marks the
// shells of its four cells, so a light between a near and a far surface seldom counts.
uint r5_light_shell(float cameraDistance)
{
    return uint(clamp((log2(max(cameraDistance, 0.001)) + 2.0) * 2.5, 0.0, 31.0));
}

// A bit for each shell between two distances.
uint r5_light_shells(float nearest, float farthest)
{
    return (~0u << r5_light_shell(nearest)) & (~0u >> (31u - r5_light_shell(farthest)));
}

struct R5LightSphere
{
    float3 center;
    float radius;
};

R5LightSphere r5_light_sphere(R5LightRecord light)
{
    R5LightSphere sphere;
    sphere.center = light.positionAndRange.xyz;
    sphere.radius = r5_light_reach(light);
    if (light.type == XRAY_R5_LIGHT_SPOT && light.projectionIndex != XRAY_R5_INVALID_INDEX)
    {
        // The beam also fits into a sphere through the lamp. Below a half angle of
        // 60 degrees that one is smaller.
        float coneCosine = cos(light.directionAndCone.w * 0.5);
        if (coneCosine > 0.5)
        {
            sphere.radius *= 0.5 / coneCosine;
            sphere.center += localShadows[light.projectionIndex].axisAndTexel.xyz * sphere.radius;
        }
    }
    // The pixels compute their positions with other rounding errors.
    sphere.radius = sphere.radius * 1.001 + 0.02;
    return sphere;
}

// Finds the lights that can reach the pixels of each tile.
[numthreads(64, 1, 1)]
void cs_light_tiles(uint3 dispatchThread : SV_DispatchThreadID)
{
    R5FrameData frame = frameData[0];
    uint lightCount = r5_light_count(frame);
    if (!r5_has_light_tiles(lightCount))
        return;

    // A group covers 8x8 tiles.
    uint group = dispatchThread.x / 64u;
    uint member = dispatchThread.x % 64u;
    uint2 groups = R5_LIGHT_TILES / 8u;
    uint2 tile = uint2(group % groups.x, group / groups.x) * 8u +
        uint2(member % 8u, member / 8u);
    uint2 size = r5_light_tile_size(frame);
    uint2 first = tile * size;
    uint2 last = min(first + size, uint2(frame.resolutionAndInvResolution.xy));

    // The distances of the pixels lie between these, and the pixels compute them with other
    // rounding errors.
    float4 corners = float4(first, last) * frame.resolutionAndInvResolution.zwzw * 2.0 - 1.0;
    float4 lengths = r5_ray_lengths(r5_view_rays(frame), corners.xzxz, corners.yyww);
    float shortest = r5_smallest(lengths) * 0.998;
    float longest = -r5_smallest(-lengths) * 1.002;
    uint shells = 0u;
    [unroll]
    for (uint index = 0u; index < 4u; ++index)
    {
        R5CellDepths cell = cellDepths[r5_cell_index(tile * 2u + uint2(index & 1u, index >> 1u))];
        if (cell.nearest < 1.0)
            shells |= r5_light_shells(
                shortest * r5_world_view_depth(frame, cell.nearest) - 0.02,
                longest * r5_world_view_depth(frame, cell.farthest) + 0.02);
    }

    R5LightTile result = (R5LightTile)0;
    if (shells != 0u)
    {
        R5TilePlanes planes = r5_tile_planes(frame, float2(first), float2(last));
        for (uint lightIndex = 0u; lightIndex < lightCount; ++lightIndex)
        {
            R5LightSphere sphere = r5_light_sphere(lights[lightIndex]);
            float cameraDistance = distance(sphere.center, frame.cameraPosition.xyz);
            if ((shells & r5_light_shells(cameraDistance - sphere.radius,
                    cameraDistance + sphere.radius)) == 0u)
                continue;
            float4 center = float4(sphere.center, 1.0);
            float4 outside = float4(dot(planes.sides[0], center), dot(planes.sides[1], center),
                dot(planes.sides[2], center), dot(planes.sides[3], center));
            if (all(outside <= sphere.radius))
                result.lights[lightIndex / 32u] |= 1u << (lightIndex % 32u);
        }
    }
    lightTiles[r5_light_tile_index(tile)] = result;
}
