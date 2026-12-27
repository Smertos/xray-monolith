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
    XRAY_R5_COLOR_OUTPUT_sceneCopy float4 sceneCopy : SV_Target0;
};

// The scene before the water, which the water refracts while it draws into the
// original.
R5CopyOutput ps_copy(R5FullscreenOutput input)
{
    R5CopyOutput output;
    output.sceneCopy = sceneColor.Load(int3(input.position.xy, 0));
    return output;
}
