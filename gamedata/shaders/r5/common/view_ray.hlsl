#ifndef XRAY_R5_VIEW_RAY_HLSL
#define XRAY_R5_VIEW_RAY_HLSL

#include "common/abi_types.hlsl"

// Finds the place of a pixel with one division instead of a matrix. The last row of a
// clip-to-world matrix depends on the depth alone, so the rest is linear on the screen,
// and the vertex shader of a full-screen triangle can prepare it.

// Goes from the camera through the pixel, with noperspective to the pixel shader.
float3 r5_view_ray(R5FrameData frame, float4x4 inverseViewProjection, float2 ndc)
{
    return mul(inverseViewProjection, float4(ndc, 0.0, 1.0)).xyz -
        frame.cameraPosition.xyz * inverseViewProjection[3][3];
}

// What the depth adds to the ray: 0 for each camera with a perspective.
float3 r5_view_ray_slope(R5FrameData frame, float4x4 inverseViewProjection)
{
    return float3(inverseViewProjection[0][2], inverseViewProjection[1][2],
        inverseViewProjection[2][2]) -
        frame.cameraPosition.xyz * inverseViewProjection[3][2];
}

// The depth buffer value in the projection that drew the pixel. The hands have only the
// first part of the range.
float r5_drawn_depth(float depth)
{
    return r5_depth_domain(depth) == XRAY_R5_DRAW_DOMAIN_WORLD ?
        depth : depth / XRAY_R5_HUD_DEPTH_SCALE;
}

// z and w of the last row of the clip-to-world matrix of the world, then of the hands. Their
// near planes are not the same.
float4 r5_depth_rows(R5FrameData frame)
{
    return float4(frame.inverseViewProjection[3].zw, frame.inverseHudViewProjection[3].zw);
}

// The depth along the view, from the depth buffer. The ray, with its slope times 1 minus
// the drawn depth, has to be multiplied by this.
float r5_view_depth(float4 rows, float depth)
{
    float2 last = r5_depth_domain(depth) == XRAY_R5_DRAW_DOMAIN_WORLD ? rows.xy : rows.zw;
    return 1.0 / (last.x * (1.0 - r5_drawn_depth(depth)) + last.y);
}

#endif
