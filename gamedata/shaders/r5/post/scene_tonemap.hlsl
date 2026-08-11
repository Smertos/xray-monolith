#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_sceneColor Texture2D<float4> sceneColor;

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

struct R5ToneMapOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
};

R5ToneMapOutput ps_tonemap(R5FullscreenOutput input)
{
    float4 scene = sceneColor.Load(int3(int2(input.position.xy), 0));
    float4 display = frameData[0].displayParameters;
    // R4 derives an exposure scale from the adapted luminance buffer. Until
    // that reduction is a graph node, use its low-luminance bound so the same
    // console toggle and strength remain effective without a second gamma
    // conversion on the sRGB swapchain.
    float exposure = max(display.x / max(display.y, 0.0001), 0.0);
    float scale = lerp(1.0, exposure, saturate(display.z));
    float3 mapped = max(scene.rgb, 0.0) * scale;
    const float whiteSquared = 1.7 * 1.7;
    mapped = mapped * (1.0 + mapped / whiteSquared) / (1.0 + mapped);

    R5ToneMapOutput output;
    output.sceneColor = float4(mapped, 1.0);
    return output;
}
