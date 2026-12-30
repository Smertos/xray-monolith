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
    return depth >= 1.0 ? 0.0 : r5_view_depth(r5_depth_rows(frame), depth);
}

// The other pixels of the mask keep the content of an earlier frame.
bool r5_in_distortion_area(R5FrameData frame, float2 pixel)
{
    return frame.rendererSettings1.z != 0u && all(pixel >= frame.distortionArea.xy) &&
        all(pixel < frame.distortionArea.zw);
}

bool r5_moves(float2 mask)
{
    return any(abs(mask - R5_NEUTRAL_DISTORTION) > 0.5 / 255.0);
}

// Where R4 combine_2_naa.ps finds the image of a pixel. "mask" is its value there.
float2 r5_distorted_position(R5FrameData frame, float2 mask,
    Texture2D<float> depthTexture, float2 pixel)
{
    float2 resolution = frame.resolutionAndInvResolution.xy;
    float2 offset = (mask - R5_NEUTRAL_DISTORTION) * 0.05;
    // R4 reads black beyond the edge of the screen.
    float2 moved = clamp(pixel + offset * resolution, 0.5, resolution - 0.5);
    // Do not pull in what is in front of this pixel.
    return r5_distortion_depth(frame, depthTexture, moved) + 0.001 <
        r5_distortion_depth(frame, depthTexture, pixel) ? pixel : moved;
}

#endif
