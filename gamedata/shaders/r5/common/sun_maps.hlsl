#ifndef XRAY_R5_SUN_MAPS_HLSL
#define XRAY_R5_SUN_MAPS_HLSL

#include "common/abi_types.hlsl"

// Which of the three shadow maps of the sun a surface uses. The first map that holds it
// does, as in R4. Beside the border of a map the next one shows through. The last map
// holds everything up to its distance.

// The part of a map that can be used, from its middle. The rest is for the filter.
static const float R5_SUN_MAP_END = 0.98;
static const float R5_SUN_MAP_BLEND = 0.1;
// The width of the maps of R4, in metres.
static const float3 R5_SUN_MAPS_OF_R4 = float3(20.0, 40.0, 160.0);

// The largest radius of the soft shadows, in whole texels, from that of R4 in texels. The
// search for casters then covers it exactly.
int r5_soft_sun_radius(float texels)
{
    return max(int(ceil(texels - 0.51)), 1);
}

// "place" is in the clip space of the map.
float r5_sun_map_share(R5SunShadowData shadow, uint map, float2 place, float viewDistance)
{
    float toBorder = R5_SUN_MAP_END - max(abs(place.x), abs(place.y));
    float toEnd = shadow.splitDistances[map] - viewDistance;
    return saturate(min(toBorder / R5_SUN_MAP_BLEND,
        toEnd / max(shadow.transitionWidths[map], 0.0001)));
}

// How far a ray from the camera stays within a part of the map. The camera is in it.
float r5_sun_map_exit(float4x4 viewProjection, float3 camera, float3 ray, float part)
{
    float2 start = mul(viewProjection, float4(camera, 1.0)).xy;
    float2 direction = mul(viewProjection, float4(ray, 0.0)).xy;
    float2 ways = (part - start * sign(direction)) / max(abs(direction), 0.000001);
    return min(ways.x, ways.y);
}

#endif
