#include "common/abi_types.hlsl"
#include "common/present.hlsl"

XRAY_R5_BINDING_sceneColor Texture2D<float4> sceneColor;
XRAY_R5_BINDING_uiColor Texture2D<float4> uiColor;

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

struct R5CopyOutput
{
    XRAY_R5_COLOR_OUTPUT_frame float4 frame : SV_Target0;
};

R5CopyOutput ps_copy(R5FullscreenOutput input)
{
    float4 scene = sceneColor.Load(int3(int2(input.position.xy), 0));
    float3 mapped = max(scene.rgb, 0.0);
    // UI is blended into a transparent FP16 target. Its RGB is therefore
    // already premultiplied by accumulated alpha even though individual UI
    // packets use conventional source-alpha blending.
    float4 ui = uiColor.Load(int3(int2(input.position.xy), 0));
    mapped = ui.rgb + mapped * (1.0 - ui.a);

    R5CopyOutput output;
    output.frame = float4(r5_present_color(mapped), 1.0);
    return output;
}
