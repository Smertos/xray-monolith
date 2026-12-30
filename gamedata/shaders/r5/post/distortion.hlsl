#include "common/abi_types.hlsl"
#include "common/distortion.hlsl"
#include "common/visor.hlsl"

// The distortion of R4 combine_2_naa.ps, and the glass of the gas mask below it.
// All three passes run only while something distorts the image or a mask is worn, and
// only there (r5_distortion_area).

#ifdef XRAY_R5_BINDING_frameData
XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_mask Texture2D<float4> mask;
XRAY_R5_BINDING_sceneCopy Texture2D<float4> sceneCopy;
XRAY_R5_BINDING_depthTexture Texture2D<float> depthTexture;
XRAY_R5_BINDING_visorCracks Texture2D<float4> visorCracks;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
#else
XRAY_R5_BINDING_sceneColor Texture2D<float4> sceneColor;
#endif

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

#ifdef XRAY_R5_COLOR_OUTPUT_mask
struct R5PrepareOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneCopy float4 sceneCopy : SV_Target0;
    XRAY_R5_COLOR_OUTPUT_mask float4 mask : SV_Target1;
};

R5PrepareOutput ps_prepare(R5FullscreenOutput input)
{
    R5PrepareOutput output;
    output.sceneCopy = sceneColor.Load(int3(input.position.xy, 0));
    output.mask = float4(R5_NEUTRAL_DISTORTION, 0.0, 127.0 / 255.0);
    return output;
}
#else
struct R5DistortOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
};

R5DistortOutput ps_distort(R5FullscreenOutput input)
{
    R5FrameData frame = frameData[0];
    // fullscreen_copy.hlsl applies the blue channel.
    float2 shift = mask.Load(int3(input.position.xy, 0)).xy;
    bool moves = r5_moves(shift);
    // The scene stays as it is.
    if (!moves && frame.visor.x <= 0.0)
        discard;
    int2 moved = int2(input.position.xy);
    [branch]
    if (moves)
        moved = int2(r5_distorted_position(frame, shift, depthTexture, input.position.xy));
    R5DistortOutput output;
    [branch]
    if (frame.visor.x > 0.0)
    {
        output.sceneColor = float4(r5_visor_color(frame, visorCracks, sceneCopy,
            materialSamplers[XRAY_R5_SAMPLER_POINT_CLAMP],
            materialSamplers[XRAY_R5_SAMPLER_CLAMP], moved), 1.0);
    }
    else
        output.sceneColor = float4(sceneCopy.Load(int3(moved, 0)).rgb, 1.0);
    return output;
}
#endif
