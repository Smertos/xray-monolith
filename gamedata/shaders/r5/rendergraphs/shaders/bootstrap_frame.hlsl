struct VertexOutput
{
    float4 position : SV_Position;
};

VertexOutput vs_main(uint vertex : SV_VertexID)
{
    VertexOutput output;
    output.position = float4(vertex == 2 ? 3.0 : -1.0,
        vertex == 1 ? 3.0 : -1.0, 0.0, 1.0);
    return output;
}

struct FragmentOutput
{
    XRAY_R5_COLOR_OUTPUT_frame float4 frame : SV_Target0;
};

FragmentOutput ps_main()
{
    FragmentOutput output;
    output.frame = float4(0.0, 0.0, 0.0, 1.0);
    return output;
}
