#include "common/abi_types.hlsl"
#include "common/bloom.hlsl"
#include "common/distortion.hlsl"

XRAY_R5_BINDING_sceneColor Texture2D<float4> sceneColor;
#ifdef XRAY_R5_BINDING_scaledScene
#include "common/present.hlsl"

XRAY_R5_BINDING_scaledScene Texture2D<float4> scaledScene;
XRAY_R5_BINDING_uiColor Texture2D<float4> uiColor;
#endif
XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_smaaWeights Texture2D<float4> smaaWeights;
XRAY_R5_BINDING_distortionMask Texture2D<float4> distortionMask;
XRAY_R5_BINDING_depthTexture Texture2D<float> depthTexture;
XRAY_R5_BINDING_bloom StructuredBuffer<R5BloomTexel> bloom;
XRAY_R5_BINDING_noise Texture2D<float4> noise;
XRAY_R5_BINDING_colorMap0 Texture2D<float4> colorMap0;
XRAY_R5_BINDING_colorMap1 Texture2D<float4> colorMap1;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];

// Set by pipeline creation when the scene has fewer pixels than the screen. ps_scaled has
// then finished it.
[[vk::constant_id(1)]] const bool XRAY_R5_SCENE_IS_SCALED = false;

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

// SMAANeighborhoodBlendingPS: mixes a pixel with the neighbor across an edge.
// See smaa.hlsl.
float3 r5_antialiased_scene(int2 pixel)
{
    R5FrameData frame = frameData[0];
    float3 color = sceneColor.Load(int3(pixel, 0)).rgb;
    if (frame.rendererSettings1.x == 0u)
        return color;
    int2 last = int2(frame.resolutionAndInvResolution.xy) - 1;
    float4 weights = smaaWeights.Load(int3(pixel, 0));
    // Right, bottom, left, top.
    float4 area = float4(
        smaaWeights.Load(int3(min(pixel + int2(1, 0), last), 0)).a,
        smaaWeights.Load(int3(min(pixel + int2(0, 1), last), 0)).g,
        weights.z, weights.x);
    if (dot(area, 1.0) < 0.00001)
        return color;
    bool horizontal = max(area.x, area.z) > max(area.y, area.w);
    float2 distances = horizontal ? area.xz : area.yw;
    float2 axis = horizontal ? float2(1.0, 0.0) : float2(0.0, 1.0);
    float2 shares = distances / dot(distances, 1.0);
    float2 uv = float2(pixel) + 0.5;
    float2 texel = frame.resolutionAndInvResolution.zw;
    SamplerState clampSampler = materialSamplers[XRAY_R5_SAMPLER_CLAMP];
    return shares.x * sceneColor.SampleLevel(clampSampler,
            (uv + axis * distances.x) * texel, 0.0).rgb +
        shares.y * sceneColor.SampleLevel(clampSampler,
            (uv - axis * distances.y) * texel, 0.0).rgb;
}

float4 r5_bloom(float2 uv)
{
    float2 position = uv * float(XRAY_R5_BLOOM_SIZE) - 0.5;
    float2 share = frac(position);
    int2 last = int(XRAY_R5_BLOOM_SIZE) - 1;
    int2 low = clamp(int2(floor(position)), int2(0, 0), last);
    int2 high = clamp(int2(floor(position)) + 1, int2(0, 0), last);
    int row = int(XRAY_R5_BLOOM_SIZE);
    return lerp(
        lerp(r5_unpack_bloom(bloom[low.y * row + low.x].color),
            r5_unpack_bloom(bloom[low.y * row + high.x].color), share.x),
        lerp(r5_unpack_bloom(bloom[high.y * row + low.x].color),
            r5_unpack_bloom(bloom[high.y * row + high.x].color), share.x),
        share.y);
}

float3 r5_film_curve(R5FrameData frame, float3 color)
{
    float a = frame.filmCurve0.x;
    float b = frame.filmCurve0.y;
    float c = frame.filmCurve0.z;
    float d = frame.filmCurve0.w;
    float e = frame.filmCurve1.x;
    float f = frame.filmCurve1.y;
    return (color * (a * color + c * b) + d * e) /
        (color * (a * color + b) + d * f) - e / f;
}

// img_corrections.h and tonemapping.h of R4.
float3 r5_corrected_image(R5FrameData frame, float3 image, float2 uv)
{
    if (frame.imageCorrections.w == 1.0)
    {
        image = r5_film_curve(frame, image * frame.filmCurve1.w) /
            r5_film_curve(frame, frame.filmCurve1.zzz);
        image = pow(max(image, 0.0), 1.0 / frame.filmGammaAndBloom.x);
    }

    const float3 luminance = float3(0.2125, 0.7154, 0.0721);
    image *= frame.imageCorrections.x;
    if (any(frame.colorGrading.rgb > 0.0))
    {
        float bright = dot(image, luminance);
        float3 tint = lerp(0.0, frame.colorGrading.rgb, saturate(bright * 2.0));
        tint = lerp(tint, 1.0, saturate(bright - 0.5) * 2.0);
        image = saturate(lerp(image, tint, saturate(bright * 0.15)));
    }
    image = lerp(dot(image, luminance).xxx, image, frame.imageCorrections.z);
    if (frame.imageCorrections.y != 1.0)
        image = pow(max(image, 0.0), 1.0 / frame.imageCorrections.y);

    if (any(frame.vignette.xy != 0.0))
    {
        // 0 in the center, 1 at the middle of an edge.
        float reach = 2.0 * length(uv - 0.5);
        float edge = sqrt(2.0) * (1.0 - saturate(frame.vignette.z));
        reach = reach > edge ? 1.0 : (edge == 0.0 ? 0.0 : reach / edge);
        image *= lerp(1.0 - frame.vignette.y, 1.0 - frame.vignette.x,
            saturate(reach));
    }
    return image;
}

// R4 combine_2_naa.ps.
float3 r5_corrected_scene(int2 pixel)
{
    R5FrameData frame = frameData[0];
    float3 image = r5_antialiased_scene(pixel);
    float2 position = float2(pixel) + 0.5;
    float2 uv = position * frame.resolutionAndInvResolution.zw;
    float4 glow = 0.0;
    float glowShare = 0.0;
    // Branches on the settings keep a pixel from paying for what does not change it.
    [branch]
    if (frame.rendererSettings1.y != 0u || frame.rendererSettings1.z != 0u)
    {
        float3 distortion = float3(R5_NEUTRAL_DISTORTION, 0.0);
        [branch]
        if (r5_in_distortion_area(frame, position))
            distortion = distortionMask.Load(int3(pixel, 0)).rgb;
        glowShare = distortion.b;
        [branch]
        if (frame.rendererSettings1.y == 2u ||
            (frame.rendererSettings1.y == 1u && distortion.b > 0.0))
        {
            [branch]
            if (r5_moves(distortion.xy))
                position = r5_distorted_position(frame, distortion.xy, depthTexture, position);
            glow = r5_bloom(position * frame.resolutionAndInvResolution.zw);
            image = 1.0 - (1.0 - image) * (1.0 - glow.rgb * glow.a);
        }
    }
    [branch]
    if (any(frame.imageCorrections != float4(1.0, 1.0, 1.0, 0.0)) ||
        any(frame.colorGrading.rgb > 0.0) || any(frame.vignette.xy != 0.0))
        image = r5_corrected_image(frame, image, uv);
    // The blue channel of the distortion mask shows only the bloom, which is
    // almost black at stock settings. Teleports are darker for that reason.
    [branch]
    if (frame.rendererSettings1.z != 0u)
        image = lerp(image, glow.rgb * 9.0, glowShare);
    // R4 keeps the result in 8 bits.
    return saturate(image);
}

// R4 phase_pp with postprocess.ps and postprocess_cm.ps.
float3 r5_screen_effects(int2 pixel)
{
    R5FrameData frame = frameData[0];
    SamplerState clampSampler = materialSamplers[XRAY_R5_SAMPLER_CLAMP];
    float2 screen = float2(pixel) * frame.resolutionAndInvResolution.zw;
    // Double vision shows two pictures, each stretched so that both still fill the screen,
    // and each between four pixels. A loop holds the shader to one copy of the corrections.
    bool twice = any(frame.effectShift.xyz != 0.0);
    int2 last = int2(frame.resolutionAndInvResolution.xy) - 1;
    float3 image = 0.0;
    [loop]
    for (uint tap = 0u; tap < (twice ? 8u : 1u); ++tap)
    {
        int2 place = pixel;
        float share = 1.0;
        if (twice)
        {
            float2 uv = screen * (1.0 - frame.effectShift.xy) +
                (0.5 + frame.effectShift.z) * frame.resolutionAndInvResolution.zw +
                (tap < 4u ? 0.0 : frame.effectShift.xy);
            float2 position = uv * frame.resolutionAndInvResolution.xy - 0.5;
            float2 between = frac(position);
            int2 corner = int2(tap & 1u, (tap >> 1u) & 1u);
            place = clamp(int2(floor(position)) + corner, int2(0, 0), last);
            float2 shares = lerp(1.0 - between, between, float2(corner));
            share = 0.5 * shares.x * shares.y;
        }
        image += share * r5_corrected_scene(place);
    }

    // Without an effect the rest changes nothing.
    [branch]
    if (all(frame.effectColor == 1.0) && all(frame.effectAdd == 0.0) &&
        frame.effectGray.a == 1.0)
        return image;
    if (frame.effectAdd.a > 0.0)
    {
        float2 brightness = float2(dot(image, 0.3333), 0.5);
        image = lerp(image, lerp(
            colorMap0.SampleLevel(clampSampler, brightness, 0.0).rgb,
            colorMap1.SampleLevel(clampSampler, brightness, 0.0).rgb,
            frame.effectShift.w), frame.effectAdd.a);
    }
    image = lerp(dot(image, frame.effectGray.rgb).xxx, image, frame.effectGray.a);
    [branch]
    if (frame.effectColor.a != 1.0)
    {
        float2 texel = frame.resolutionAndInvResolution.zw * frame.effectNoise.zw;
        float3 grain = noise.SampleGrad(materialSamplers[XRAY_R5_SAMPLER_LINEAR],
            frame.effectNoise.xy + screen * frame.effectNoise.zw,
            float2(texel.x, 0.0), float2(0.0, texel.y)).rgb;
        image = lerp(2.0 * image * grain, image, frame.effectColor.a);
    }
    return image * frame.effectColor.rgb + frame.effectAdd.rgb;
}

#ifdef XRAY_R5_COLOR_OUTPUT_color
struct R5ScaledOutput
{
    XRAY_R5_COLOR_OUTPUT_color float4 color : SV_Target0;
};

R5ScaledOutput ps_scaled(R5FullscreenOutput input)
{
    R5ScaledOutput output;
    output.color = float4(r5_screen_effects(int2(input.position.xy)), 1.0);
    return output;
}
#endif

#ifdef XRAY_R5_BINDING_scaledScene
// Weights of four texels at these distances. "edge" is the direction across an edge as
// (cos 2a, sin 2a), times its strength.
float4 r5_enlarge_weights(float4 x, float4 y, float2 edge)
{
    // Squares of the distance. The second one counts less along an edge than across it.
    float4 distance = x * x + y * y;
    float4 shaped = distance * (1.0 - length(edge)) + (x * x - y * y) * edge.x + 2.0 * x * y * edge.y;
    float4 window = saturate(1.0 - 0.25 * distance);
    // Texels farther than one count against the color, which sharpens.
    return window * window * window * (1.0 - shaped);
}

// Enlarges the finished scene with the 4x4 texels around the pixel. Along an edge the
// filter reaches farther, so a slanted edge gets no steps.
float3 r5_enlarged_scene(float2 position)
{
    float2 size = frameData[0].resolutionAndInvResolution.xy;
    float2 texel = frameData[0].resolutionAndInvResolution.zw;
    float2 screen;
    uiColor.GetDimensions(screen.x, screen.y);
    float2 center = position * size / screen - 0.5;
    float2 corner = floor(center);
    float2 share = center - corner;

    // Four blocks of 2x2 texels: top left, top right, bottom left, bottom right. A gather
    // returns the texels (0, 1), (1, 1), (1, 0), (0, 0) of a block.
    SamplerState clampSampler = materialSamplers[XRAY_R5_SAMPLER_CLAMP];
    float4 green[4];
    [unroll]
    for (uint block = 0u; block < 4u; ++block)
        green[block] = scaledScene.GatherGreen(clampSampler,
            (corner + 2.0 * float2(block & 1u, block >> 1u)) * texel);

    // Slopes of green, which has most of the brightness, at the four nearest texels:
    // top left, top right, bottom left, bottom right.
    float4 slopeX = float4(green[1].x - green[0].x, green[1].y - green[0].y,
        green[3].w - green[2].w, green[3].z - green[2].z);
    float4 slopeY = float4(green[2].z - green[0].z, green[3].w - green[1].w,
        green[2].y - green[0].y, green[3].x - green[1].x);
    float4 near = float4((1.0 - share.x) * (1.0 - share.y), share.x * (1.0 - share.y),
        (1.0 - share.x) * share.y, share.x * share.y);
    // Slopes in all directions, as in leaves, cancel out.
    float2 edge = float2(dot(near, slopeX * slopeX - slopeY * slopeY),
        2.0 * dot(near, slopeX * slopeY)) /
        (dot(near, slopeX * slopeX + slopeY * slopeY) + 0.001);
    edge *= 0.3 * dot(edge, edge);

    float3 color = 0.0;
    float total = 0.0;
    float3 low = 1.0;
    float3 high = 0.0;
    // With all texels at once, a chip of Intel has only registers for 8 pixels per thread
    // instead of 16. So this loop reads green again and must not be unrolled.
    [loop]
    for (uint part = 0u; part < 4u; ++part)
    {
        float2 place = 2.0 * float2(part & 1u, part >> 1u);
        float2 uv = (corner + place) * texel;
        float4 red = scaledScene.GatherRed(clampSampler, uv);
        float4 greens = scaledScene.GatherGreen(clampSampler, uv);
        float4 blue = scaledScene.GatherBlue(clampSampler, uv);
        float2 first = place - 1.0 - share;
        float4 weights = r5_enlarge_weights(first.x + float4(0.0, 1.0, 1.0, 0.0),
            first.y + float4(1.0, 1.0, 0.0, 0.0), edge);
        color += float3(dot(weights, red), dot(weights, greens), dot(weights, blue));
        total += dot(weights, 1.0);
        // The block has one of the four nearest texels.
        float4 nearest = float4(part == 1u, part == 0u, part == 2u, part == 3u);
        float3 side = float3(dot(nearest, red), dot(nearest, greens), dot(nearest, blue));
        low = min(low, side);
        high = max(high, side);
    }
    // Sharpening must not put bright or dark lines beside an edge.
    return clamp(color / total, low, high);
}

struct R5CopyOutput
{
    XRAY_R5_COLOR_OUTPUT_frame float4 frame : SV_Target0;
};

R5CopyOutput ps_copy(R5FullscreenOutput input)
{
    // R4 rounds the scene to 8 bits before the UI covers it.
    float3 mapped;
    if (XRAY_R5_SCENE_IS_SCALED)
        mapped = r5_enlarged_scene(input.position.xy);
    else
        mapped = saturate(r5_screen_effects(int2(input.position.xy)));
    // UI is blended into a transparent FP16 target. Its RGB is therefore
    // already premultiplied by accumulated alpha even though individual UI
    // packets use conventional source-alpha blending.
    float4 ui = uiColor.Load(int3(int2(input.position.xy), 0));
    mapped = ui.rgb + mapped * (1.0 - ui.a);

    R5CopyOutput output;
    output.frame = float4(r5_present_color(mapped), 1.0);
    return output;
}
#endif
