#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/tonemap.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_exposure StructuredBuffer<R5ExposureState> exposure;
XRAY_R5_BINDING_litScene Texture2D<float4> litScene;
XRAY_R5_BINDING_sky0 TextureCube<float4> sky0;
XRAY_R5_BINDING_sky1 TextureCube<float4> sky1;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_cloud0 Texture2D<float4> cloud0;
XRAY_R5_BINDING_cloud1 Texture2D<float4> cloud1;
XRAY_R5_BINDING_sunDisc Texture2D<float4> sunDisc;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];

struct R5FullscreenOutput
{
    float4 position : SV_Position;
};

R5FullscreenOutput vs_fullscreen(uint vertex : SV_VertexID)
{
    R5FullscreenOutput output;
    output.position = float4(vertex == 2 ? 3.0 : -1.0,
        vertex == 1 ? 3.0 : -1.0, 0.0, 1.0);
    return output;
}

struct R5CloudOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
    // R4's rt_Generic_1. Only cs_luminance reads it so far.
    XRAY_R5_COLOR_OUTPUT_brightColor float4 brightColor : SV_Target1;
};

// effects_sun.ps. R4 blends the sun between the sky and the clouds, and keeps it
// out of the bright image.
float3 r5_sun_disc(R5FrameData frame, float2 ndc)
{
    float2 offset = (ndc - frame.sunDisc.xy) / frame.sunDisc.zw;
    float2 uv = float2(0.5 - 0.5 * offset.x, 0.5 + 0.5 * offset.y);
    // The gradients stay valid, because every pixel of a quad computes the same.
    float2 gradient = 0.5 * abs(2.0 * frame.resolutionAndInvResolution.zw /
        frame.sunDisc.zw);
    if (any(abs(offset) > 1.0))
        return 0.0;
    float4 source = saturate(sunDisc.SampleGrad(materialSamplers[0], uv,
        float2(gradient.x, 0.0), float2(0.0, gradient.y)) * frame.sunDiscColor);
    return source.rgb * source.a;
}

// R4 draws the sky on a box whose sides map the horizon to the bottom of the
// cubemap: texture height is 2y - 1 above the horizon and about -1 below it.
float3 r5_sky_box_direction(float3 direction)
{
    float3 box = direction /
        max(max(abs(direction.x), abs(direction.y)), abs(direction.z));
    box.y = box.y >= 0.0 ? box.y * 2.0 - 1.0 : box.y * 0.01 - 1.0;
    return box;
}

// Of the blended sky cubes before any fog, in the range of the bright image.
float3 r5_sky_color(R5FrameData frame, float3 direction, float scale)
{
    direction = r5_sky_box_direction(direction);
    float3 light = lerp(sky0.SampleLevel(materialSamplers[0], direction, 0.0).rgb,
        sky1.SampleLevel(materialSamplers[0], direction, 0.0).rgb,
        saturate(frame.skyColorAndWeight.w));
    return r5_tonemap(light * frame.skyColorAndWeight.rgb * 1.7, scale);
}

struct R5CloudCoordinates
{
    float2 position0;
    float2 position1;
    float2 dx;
    float2 dy;
    float height;
};

// R4 renders a unit hemisphere scaled by (10, 0.4, 10). Intersecting a centered
// view ray with that ellipsoid produces the same local position without carrying a
// dedicated cloud mesh. Every pixel must call this, also one without sky, because
// the gradients need its neighbors.
R5CloudCoordinates r5_cloud_coordinates(R5FrameData frame, float3 direction)
{
    // The wind directions reach R4's clouds.vs in an unswizzled D3DCOLOR, which
    // exchanges the x of one with the y of the other.
    const float2 direction0 = float2(0.38268343, 0.70710678);
    const float2 direction1 = float2(-0.92387953, -0.70710678);
    float3 localPosition = normalize(direction / float3(10.0, 0.4, 10.0));
    float time = frame.timeAndFrame.x;
    R5CloudCoordinates output;
    output.position0 = localPosition.xz * 0.7 + direction0 * time * 0.01;
    output.position1 = localPosition.xz * 2.8 + direction1 * time * 0.005;
    output.dx = ddx(localPosition.xz);
    output.dy = ddy(localPosition.xz);
    output.height = localPosition.y;
    return output;
}

float3 r5_add_clouds(R5FrameData frame, float3 color, R5CloudCoordinates at, float scale)
{
    if (frame.cloudsColor.a <= 0.0001 || at.height <= 0.0)
        return color;
    // Clouds are not tone mapped; their light only takes the scale.
    float4 clouds = frame.cloudsColor * (
        cloud0.SampleGrad(materialSamplers[0], at.position0, at.dx * 0.7, at.dy * 0.7) +
        cloud1.SampleGrad(materialSamplers[0], at.position1, at.dx * 2.8, at.dy * 2.8));
    clouds.a *= pow(saturate(at.height), 25.0);
    return lerp(color, saturate(clouds.rgb * scale), saturate(clouds.a));
}

// R4 draws sky and clouds first, then blends combine_1 over them with the squared
// fog factor, so distant geometry dissolves into the actual sky. Fog is mixed before
// tone mapping, the sky after it.
R5CloudOutput ps_clouds(R5FullscreenOutput input)
{
    int2 pixel = int2(input.position.xy);
    R5FrameData frame = frameData[0];
    float scale = exposure[0].applied;
    float2 ndc = input.position.xy * frame.resolutionAndInvResolution.zw * 2.0 - 1.0;
    float depth = sceneDepth.Load(int3(pixel, 0));
    bool isSky = r5_is_sky(depth);
    float fog = isSky ? 1.0 : r5_fog_factor(frame, ndc, depth);
    float share = fog * fog;
    float3 direction = normalize(
        r5_unproject(frame.inverseViewProjection, ndc, 1.0) -
        frame.cameraPosition.xyz);
    float sine;
    float cosine;
    sincos(-frame.skyRotationAndPadding.x, sine, cosine);
    direction = float3(cosine * direction.x + sine * direction.z,
        direction.y, -sine * direction.x + cosine * direction.z);
    R5CloudCoordinates cloudsAt = r5_cloud_coordinates(frame, direction);
    float3 color = 0.0;
    float3 bright = 0.0;
    // Below half a step of the 8-bit image nobody sees the sky.
    [branch]
    if (share > 0.5 / 255.0)
    {
        color = r5_sky_color(frame, direction, scale);
        // sky2.ps divides the tone-mapped sky; clouds do not reach this image.
        bright = saturate(color / XRAY_R5_BRIGHT_RANGE);
        color = saturate(color);
        if (isSky && frame.sunDiscColor.a > 0.0)
            color = saturate(color + r5_sun_disc(frame, ndc));
        color = r5_add_clouds(frame, color, cloudsAt, scale);
    }
    else
        share = 0.0;
    if (!isSky)
    {
        float3 fogged = lerp(litScene.Load(int3(pixel, 0)).rgb,
            frame.fogColor.rgb, fog);
        color = lerp(saturate(r5_tonemap(fogged, scale)), color, share);
        bright = lerp(saturate(max(fogged, 0.0) * scale / XRAY_R5_BRIGHT_RANGE),
            bright, share);
    }

    R5CloudOutput output;
    output.sceneColor = float4(color, 1.0);
    output.brightColor = float4(bright, 1.0);
    return output;
}
