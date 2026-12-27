#include "common/abi_types.hlsl"
#include "common/bloom.hlsl"
#include "common/distortion.hlsl"
#include "common/present.hlsl"

XRAY_R5_BINDING_sceneColor Texture2D<float4> sceneColor;
XRAY_R5_BINDING_uiColor Texture2D<float4> uiColor;
XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_smaaWeights Texture2D<float4> smaaWeights;
XRAY_R5_BINDING_distortionMask Texture2D<float4> distortionMask;
XRAY_R5_BINDING_depthTexture Texture2D<float> depthTexture;
XRAY_R5_BINDING_bloom StructuredBuffer<R5BloomTexel> bloom;
XRAY_R5_BINDING_noise Texture2D<float4> noise;
XRAY_R5_BINDING_colorMap0 Texture2D<float4> colorMap0;
XRAY_R5_BINDING_colorMap1 Texture2D<float4> colorMap1;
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

// R4 combine_2_naa.ps with img_corrections.h and tonemapping.h.
float3 r5_corrected_scene(int2 pixel)
{
    R5FrameData frame = frameData[0];
    float3 image = r5_antialiased_scene(pixel);
    float2 uv = (float2(pixel) + 0.5) * frame.resolutionAndInvResolution.zw;
    float4 glow = 0.0;
    [branch]
    if (frame.rendererSettings1.y != 0u)
    {
        float2 position = float2(pixel) + 0.5;
        if (frame.rendererSettings1.z != 0u)
            position = r5_distorted_position(frame, distortionMask, depthTexture, position);
        glow = r5_bloom(position * frame.resolutionAndInvResolution.zw);
        image = 1.0 - (1.0 - image) * (1.0 - glow.rgb * glow.a);
    }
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
    // The blue channel of the distortion mask shows only the bloom, which is
    // almost black at stock settings. Teleports are darker for that reason.
    [branch]
    if (frame.rendererSettings1.z != 0u)
        image = lerp(image, glow.rgb * 9.0, distortionMask.Load(int3(pixel, 0)).b);
    // R4 keeps the result in 8 bits.
    return saturate(image);
}

// The scene between four pixels.
float3 r5_scene_between(float2 uv)
{
    int2 size = int2(frameData[0].resolutionAndInvResolution.xy);
    float2 position = uv * float2(size) - 0.5;
    float2 share = frac(position);
    int2 first = int2(floor(position));
    int2 low = clamp(first, int2(0, 0), size - 1);
    int2 high = clamp(first + 1, int2(0, 0), size - 1);
    return lerp(
        lerp(r5_corrected_scene(low),
            r5_corrected_scene(int2(high.x, low.y)), share.x),
        lerp(r5_corrected_scene(int2(low.x, high.y)),
            r5_corrected_scene(high), share.x), share.y);
}

// R4 phase_pp with postprocess.ps and postprocess_cm.ps.
float3 r5_screen_effects(int2 pixel)
{
    R5FrameData frame = frameData[0];
    SamplerState clampSampler = materialSamplers[XRAY_R5_SAMPLER_CLAMP];
    float2 screen = float2(pixel) * frame.resolutionAndInvResolution.zw;
    float3 image;
    [branch]
    if (any(frame.effectShift.xyz != 0.0))
    {
        // Two pictures, each stretched so that both still fill the screen.
        float2 uv = screen * (1.0 - frame.effectShift.xy) +
            (0.5 + frame.effectShift.z) * frame.resolutionAndInvResolution.zw;
        image = 0.5 * (r5_scene_between(uv) +
            r5_scene_between(uv + frame.effectShift.xy));
    }
    else
        image = r5_corrected_scene(pixel);

    if (frame.effectAdd.a > 0.0)
    {
        float2 brightness = float2(dot(image, 0.3333), 0.5);
        image = lerp(image, lerp(
            colorMap0.SampleLevel(clampSampler, brightness, 0.0).rgb,
            colorMap1.SampleLevel(clampSampler, brightness, 0.0).rgb,
            frame.effectShift.w), frame.effectAdd.a);
    }
    image = lerp(dot(image, frame.effectGray.rgb).xxx, image, frame.effectGray.a);
    float3 grain = noise.Sample(materialSamplers[0],
        frame.effectNoise.xy + screen * frame.effectNoise.zw).rgb;
    image = lerp(2.0 * image * grain, image, frame.effectColor.a);
    return image * frame.effectColor.rgb + frame.effectAdd.rgb;
}

struct R5CopyOutput
{
    XRAY_R5_COLOR_OUTPUT_frame float4 frame : SV_Target0;
};

R5CopyOutput ps_copy(R5FullscreenOutput input)
{
    // R4 rounds the scene to 8 bits before the UI covers it.
    float3 mapped = saturate(r5_screen_effects(int2(input.position.xy)));
    // UI is blended into a transparent FP16 target. Its RGB is therefore
    // already premultiplied by accumulated alpha even though individual UI
    // packets use conventional source-alpha blending.
    float4 ui = uiColor.Load(int3(int2(input.position.xy), 0));
    mapped = ui.rgb + mapped * (1.0 - ui.a);

    R5CopyOutput output;
    output.frame = float4(r5_present_color(mapped), 1.0);
    return output;
}
