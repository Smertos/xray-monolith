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

struct R5CopyOutput
{
    XRAY_R5_COLOR_OUTPUT_frame float4 frame : SV_Target0;
};

R5CopyOutput ps_copy(R5FullscreenOutput input)
{
    R5CopyOutput output;
    output.frame = sceneColor.Load(int3(int2(input.position.xy), 0));
    return output;
}
