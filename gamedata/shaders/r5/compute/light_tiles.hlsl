#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/surface.hlsl"
#include "lighting/light_tiles.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_lights StructuredBuffer<R5LightRecord> lights;
XRAY_R5_BINDING_localShadows StructuredBuffer<R5LocalShadowRecord> localShadows;
XRAY_R5_BINDING_gbufferAlbedo Texture2D<float4> gbufferAlbedo;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_lightTiles RWStructuredBuffer<R5LightTile> lightTiles;

static const uint R5_DRAW_DOMAINS = 3u;

// Shells around the camera that grow by a third, from 0.25 m to 1.7 km. A tile
// marks the shells of its pixels, so a light between a near and a far surface
// does not count.
uint r5_light_shell(float cameraDistance)
{
    return uint(clamp((log2(max(cameraDistance, 0.001)) + 2.0) * 2.5, 0.0, 31.0));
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

// The planes through the edges of a tile. They face away from it.
struct R5TilePlanes
{
    float4 sides[4];
};

R5TilePlanes r5_tile_planes(R5FrameData frame, uint domain, float2 first, float2 last)
{
    float4 rectangle = float4(first, last) *
        frame.resolutionAndInvResolution.zwzw * 2.0 - 1.0;
    float2 corners[4] = {rectangle.xy, rectangle.zy, rectangle.zw, rectangle.xw};
    float scale = domain == XRAY_R5_DRAW_DOMAIN_WORLD ? 1.0 : XRAY_R5_HUD_DEPTH_SCALE;
    // The far end is a thousand times the near plane away, because there the
    // corners of a tile lie far enough apart for a precise plane.
    float3 ends[4];
    uint corner;
    [unroll]
    for (corner = 0u; corner < 4u; ++corner)
        ends[corner] = r5_world_position(frame, domain, corners[corner], 0.999 * scale);
    R5TilePlanes planes;
    [unroll]
    for (corner = 0u; corner < 4u; ++corner)
    {
        float3 near = r5_world_position(frame, domain, corners[corner], 0.0);
        float3 normal = normalize(cross(ends[corner] - near,
            ends[(corner + 1u) & 3u] - ends[corner]));
        float offset = -dot(normal, ends[corner]);
        // The handedness of the projection decides where the normal points.
        planes.sides[corner] = float4(normal, offset) *
            (dot(normal, ends[(corner + 2u) & 3u]) + offset > 0.0 ? -1.0 : 1.0);
    }
    return planes;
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

    uint shells[R5_DRAW_DOMAINS] = {0u, 0u, 0u};
    for (uint y = first.y; y < last.y; ++y)
    {
        for (uint x = first.x; x < last.x; ++x)
        {
            float depth = sceneDepth.Load(int3(x, y, 0));
            if (r5_is_sky(depth))
                continue;
            uint domain = r5_decode_draw_domain(gbufferAlbedo.Load(int3(x, y, 0)).a);
            float2 uv = (float2(x, y) + 0.5) * frame.resolutionAndInvResolution.zw;
            float3 position = r5_world_position(frame, domain, uv * 2.0 - 1.0, depth);
            shells[domain] |= 1u << r5_light_shell(
                distance(position, frame.cameraPosition.xyz));
        }
    }

    R5LightTile result = (R5LightTile)0;
    for (uint domain = 0u; domain < R5_DRAW_DOMAINS; ++domain)
    {
        if (shells[domain] == 0u)
            continue;
        R5TilePlanes planes = r5_tile_planes(frame, domain, float2(first), float2(last));
        for (uint lightIndex = 0u; lightIndex < lightCount; ++lightIndex)
        {
            R5LightSphere sphere = r5_light_sphere(lights[lightIndex]);
            float cameraDistance = distance(sphere.center, frame.cameraPosition.xyz);
            uint nearest = r5_light_shell(cameraDistance - sphere.radius);
            uint farthest = r5_light_shell(cameraDistance + sphere.radius);
            uint reached = (~0u << nearest) & (~0u >> (31u - farthest));
            if ((shells[domain] & reached) == 0u)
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
