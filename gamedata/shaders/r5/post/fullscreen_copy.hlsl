#include "common/abi_types.hlsl"
#include "common/present.hlsl"

XRAY_R5_BINDING_sceneColor Texture2D<float4> sceneColor;
XRAY_R5_BINDING_uiColor Texture2D<float4> uiColor;
XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_smaaWeights Texture2D<float4> smaaWeights;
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
        lerp(r5_antialiased_scene(low),
            r5_antialiased_scene(int2(high.x, low.y)), share.x),
        lerp(r5_antialiased_scene(int2(low.x, high.y)),
            r5_antialiased_scene(high), share.x), share.y);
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
        image = r5_antialiased_scene(pixel);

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
