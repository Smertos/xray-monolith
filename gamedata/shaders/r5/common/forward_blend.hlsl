#ifndef XRAY_R5_FORWARD_BLEND_HLSL
#define XRAY_R5_FORWARD_BLEND_HLSL

#include "common/abi_types.hlsl"

// Shared rules of the blended draws that follow the opaque scene.

static const uint XRAY_R5_DRAW_BLEND_SHIFT = 6u;
static const uint XRAY_R5_DRAW_BLEND_MASK = 7u;
// R5WaterKind or R5TransparentKind, by stream.
static const uint XRAY_R5_DRAW_KIND_SHIFT = 9u;
static const uint XRAY_R5_DRAW_KIND_MASK = 15u;
static const uint XRAY_R5_DRAW_REFLECTION_SHIFT = 13u;
static const uint XRAY_R5_DRAW_BLEND_ALPHA = 0u;
static const uint XRAY_R5_DRAW_BLEND_ADD = 1u;
static const uint XRAY_R5_DRAW_BLEND_ALPHA_ADD = 2u;
static const uint XRAY_R5_DRAW_BLEND_MULTIPLY = 3u;
static const uint XRAY_R5_DRAW_BLEND_MULTIPLY_2X = 4u;
static const uint XRAY_R5_DRAW_BLEND_REPLACE = 5u;
static const uint XRAY_R5_DRAW_BLEND_SOURCE_COLOR = 6u;

// Dual-source blending: result = color + destination * destinationFactor.
struct R5BlendOutput
{
    float3 color;
    float3 destinationFactor;
};

R5BlendOutput r5_blend_output(uint drawFlags, float4 source)
{
    // R4 blends into a UNORM target, which clamps the source.
    source = saturate(source);
    uint blend = (drawFlags >> XRAY_R5_DRAW_BLEND_SHIFT) & XRAY_R5_DRAW_BLEND_MASK;
    R5BlendOutput output;
    output.color = source.rgb;
    output.destinationFactor = 1.0;
    if (blend == XRAY_R5_DRAW_BLEND_ALPHA)
    {
        output.color = source.rgb * source.a;
        output.destinationFactor = 1.0 - source.a;
    }
    else if (blend == XRAY_R5_DRAW_BLEND_ALPHA_ADD)
        output.color = source.rgb * source.a;
    else if (blend == XRAY_R5_DRAW_BLEND_MULTIPLY)
    {
        output.color = 0.0;
        output.destinationFactor = source.rgb;
    }
    else if (blend == XRAY_R5_DRAW_BLEND_MULTIPLY_2X)
    {
        output.color = 0.0;
        output.destinationFactor = 2.0 * source.rgb;
    }
    else if (blend == XRAY_R5_DRAW_BLEND_REPLACE)
        output.destinationFactor = 0.0;
    else if (blend == XRAY_R5_DRAW_BLEND_SOURCE_COLOR)
    {
        output.color = source.rgb * source.rgb;
        output.destinationFactor = 1.0 - source.a;
    }
    return output;
}

// R4 calc_fogging: 1 in front of the fog, 0 where it is opaque. The distance is
// planar, unlike the radial distance of the deferred fog.
float r5_forward_fog(R5FrameData frame, float3 worldPosition)
{
    float fogRange = frame.fogParameters.y - frame.fogParameters.x;
    if (fogRange <= 0.0)
        return 1.0;
    float4 plane = frame.viewProjection[2] + frame.viewProjection[3];
    float viewDistance = dot(plane, float4(worldPosition, 1.0)) / length(plane.xyz);
    return saturate(1.0 - (viewDistance - frame.fogParameters.x) / fogRange);
}

// Level vertices without a lightmap store their baked light and sun occlusion
// here; see pack_level_vertex_color in R5RenderInterface.cpp.
float4 r5_unpack_vertex_color(float2 packed)
{
    uint2 bits = uint2(int2(round(packed * 32768.0))) & 0xffffu;
    return float4(bits.y & 0xffu, bits.x >> 8u, bits.x & 0xffu, bits.y >> 8u) *
        (1.0 / 255.0);
}

// R4 v_hemi and v_sun: the light of forward level geometry.
float3 r5_forward_hemi_light(R5FrameData frame, float3 normal)
{
    return frame.forwardHemi.rgb * (0.5 + 0.5 * normal.y);
}

float3 r5_forward_sun_light(R5FrameData frame, float3 normal)
{
    return frame.forwardSun.rgb * dot(normal, -frame.sunDirection.xyz);
}

float3 r5_forward_level_light(
    R5FrameData frame, float3 normal, float hemi, float4 vertexColor)
{
    return vertexColor.rgb + r5_forward_hemi_light(frame, normal) * hemi +
        r5_forward_sun_light(frame, normal) * vertexColor.a +
        frame.forwardAmbientAndWater.rgb;
}

// R4 calc_model_lq_lighting. L_material scales the sky and the sun by 0.75 of
// the light that CROS_impl traces for the object. R5 does not trace it yet, so
// every object receives full light.
float3 r5_forward_model_light(R5FrameData frame, float3 normal)
{
    const float occlusion = 0.75;
    return frame.forwardAmbientAndWater.rgb +
        occlusion * max(normal.y, 0.0) * frame.forwardHemi.rgb +
        occlusion * saturate(dot(normal, -frame.sunDirection.xyz)) *
            frame.forwardSun.rgb;
}

// R4 Contrast(x, 2).
float r5_contrast_square(float value)
{
    bool aboveHalf = value > 0.5;
    float raised = saturate(2.0 * (aboveHalf ? 1.0 - value : value));
    float result = 0.5 * raised * raised;
    return aboveHalf ? 1.0 - result : result;
}

// The view depth of the opaque scene at a pixel.
float r5_scene_view_depth(R5FrameData frame, float2 pixel, float sceneDepth)
{
    float2 ndc = pixel * frame.resolutionAndInvResolution.zw * 2.0 - 1.0;
    // Both HUD projections share the near and far planes of the world, so the
    // view depth does not depend on which of them drew the pixel.
    uint domain = sceneDepth < XRAY_R5_HUD_DEPTH_SCALE ?
        XRAY_R5_DRAW_DOMAIN_HUD : XRAY_R5_DRAW_DOMAIN_WORLD;
    return dot(frame.viewProjection[3],
        float4(r5_world_position(frame, domain, ndc, sceneDepth), 1.0));
}

// R4 soft particles: 0 where the draw touches the opaque scene behind it, 1
// from about 0.87 m in front. clipDepth is clip-space z before the HUD depth
// range, which R4 compares with the view depth of the scene.
float r5_soft_fade(R5FrameData frame, float2 pixel, float sceneDepth,
    float clipDepth)
{
    // The sky has no surface to touch.
    if (sceneDepth >= 1.0)
        return 1.0;
    float viewDepth = r5_scene_view_depth(frame, pixel, sceneDepth);
    const float depthEpsilon = 0.1;
    float separation = viewDepth - clipDepth - depthEpsilon;
    // A HUD draw can pass the depth test behind the scene, and stays visible.
    if (separation < -2.0 * depthEpsilon)
        return 1.0;
    return r5_contrast_square(saturate(separation * 1.3));
}

#endif
