#ifndef XRAY_R5_SUN_SHAFTS_HLSL
#define XRAY_R5_SUN_SHAFTS_HLSL

#include "common/fog.hlsl"
#include "common/view_ray.hlsl"

// R4 accum_volumetric_sun.ps. gameplay_sun_shafts adds the light to the picture, and
// gameplay_luminance to what the exposure follows.

// What a view ray needs. The vertex shader of the full screen can prepare it.
struct R5ShaftRays
{
    // The ray of r5_view_ray in the last shadow map, for the world and for the hands.
    noperspective float3 world : TEXCOORD0;
    noperspective float3 hand : TEXCOORD1;
    nointerpolation float3 worldSlope : TEXCOORD2;
    nointerpolation float3 handSlope : TEXCOORD3;
    nointerpolation float4 depthRows : TEXCOORD4;
    // The place of the camera in the map.
    nointerpolation float3 start : TEXCOORD5;
    nointerpolation float density : TEXCOORD6;
    nointerpolation uint hasMap : TEXCOORD7;
};

R5ShaftRays r5_shaft_rays(R5FrameData frame, R5SunShadowData shadow, float2 ndc)
{
    // The map looks along parallel rays, so the way through it is a straight line.
    float3 toMap = float3(0.5, 0.5, 1.0);
    float3x3 turn = (float3x3)shadow.viewProjection2;
    float4x4 toWorld = frame.inverseViewProjection;
    float4x4 handToWorld = frame.inverseHudViewProjection;
    R5ShaftRays rays;
    rays.world = mul(turn, r5_view_ray(frame, toWorld, ndc)) * toMap;
    rays.worldSlope = mul(turn, r5_view_ray_slope(frame, toWorld)) * toMap;
    // The matrix of the hands starts at the camera.
    rays.hand = mul(turn, mul(handToWorld, float4(ndc, 0.0, 1.0)).xyz) * toMap;
    rays.handSlope = mul(turn,
        float3(handToWorld[0][2], handToWorld[1][2], handToWorld[2][2])) * toMap;
    rays.depthRows = r5_depth_rows(frame);
    rays.start = mul(shadow.viewProjection2, float4(frame.cameraPosition.xyz, 1.0)).xyz *
        toMap + float3(0.5, 0.5, shadow.depthBias.z);
    // More toward the sun.
    rays.density = frame.sunShafts.x * (0.6 - 0.4 * dot(
        normalize(frame.sunDirection.xyz), normalize(frame.viewProjection[3].xyz)));
    rays.hasMap = shadow.settings.x & 4u;
    return rays;
}

// Whether the whole picture shows a closed room, without shafts; see r5_sun_shadow.
bool r5_no_shafts(R5ShaftRays rays, R5SunViewState firstView)
{
    return rays.hasMap != 0u && firstView.seesSky == 0u;
}

// How much of the sun the air between the camera and the surface of a pixel scatters.
float r5_sun_shafts(R5ShaftRays rays, Texture2D<float> shadowMap,
    SamplerComparisonState compare, float count, float2 pixel, float depth)
{
    [branch]
    if (r5_is_sky(depth) || rays.hasMap == 0u)
        return rays.density;
    bool isHand = r5_depth_domain(depth) != XRAY_R5_DRAW_DOMAIN_WORLD;
    float viewDepth = r5_view_depth(rays.depthRows, depth);
    depth = r5_drawn_depth(depth);
    float3 way = viewDepth * (isHand ? rays.hand + rays.handSlope * (1.0 - depth) :
        rays.world + rays.worldSlope * (1.0 - depth));
    // R4 reads a random texture here, also between -1 and 1.
    float jitter = 2.0 * frac(52.9829189 *
        frac(dot(pixel, float2(0.06711056, 0.00583715)))) - 1.0;
    float stride = (count - jitter) / (count * count);
    // R4 leaves out what is nearer than 0.3 m.
    float nearest = 0.3 / viewDepth;
    float part = 1.0;
    float visible = 0.0;
    // The number of samples is 15, 25 or 30.
    const float Together = 5.0;
    [loop]
    for (float index = 0.0; index < count; index += Together)
    {
        [unroll]
        for (float sample = 0.0; sample < Together; sample += 1.0)
        {
            float here = part - sample * stride;
            // sample_hw_pcf of R4. Beyond the edge of the map its last texel counts.
            float3 place = rays.start + way * here;
            float lit = shadowMap.SampleCmpLevelZero(compare, place.xy, saturate(place.z));
            visible += here > nearest ? lit : 0.0;
        }
        part -= Together * stride;
    }
    return rays.density * visible / count;
}

#endif
