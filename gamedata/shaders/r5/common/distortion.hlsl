#ifndef XRAY_R5_DISTORTION_HLSL
#define XRAY_R5_DISTORTION_HLSL

#include "common/forward_blend.hlsl"

static const float2 R5_NEUTRAL_DISTORTION = 127.0 / 255.0;

// R4 clears its position buffer to 0, so the sky never blocks and never moves
// into the picture of a surface.
float r5_distortion_depth(
    R5FrameData frame, Texture2D<float> depthTexture, float2 pixel)
{
    float depth = depthTexture.Load(int3(pixel, 0));
    return depth >= 1.0 ? 0.0 : r5_scene_view_depth(frame, pixel, depth);
}

// Where R4 combine_2_naa.ps finds the image of a pixel.
float2 r5_distorted_position(R5FrameData frame, Texture2D<float4> mask,
    Texture2D<float> depthTexture, float2 pixel)
{
    float2 resolution = frame.resolutionAndInvResolution.xy;
    float2 offset = (mask.Load(int3(pixel, 0)).xy - R5_NEUTRAL_DISTORTION) * 0.05;
    // R4 reads black beyond the edge of the screen.
    float2 moved = clamp(pixel + offset * resolution, 0.5, resolution - 0.5);
    // Do not pull in what is in front of this pixel.
    return r5_distortion_depth(frame, depthTexture, moved) + 0.001 <
        r5_distortion_depth(frame, depthTexture, pixel) ? pixel : moved;
}

#endif
