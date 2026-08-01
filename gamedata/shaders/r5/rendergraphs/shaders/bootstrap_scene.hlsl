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
    XRAY_R5_COLOR_OUTPUT_color float4 color : SV_Target0;
};

FragmentOutput ps_main()
{
    FragmentOutput output;
    output.color = float4(0.035, 0.075, 0.12, 1.0);
    return output;
}
