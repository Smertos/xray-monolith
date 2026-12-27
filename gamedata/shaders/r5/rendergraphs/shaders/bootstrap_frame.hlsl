#include "common/present.hlsl"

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

XRAY_R5_BINDING_scene Texture2D<float4> scene;

FragmentOutput ps_main(float4 position : SV_Position)
{
    FragmentOutput output;
    float4 color = scene.Load(int3(int2(position.xy), 0));
    output.frame = float4(r5_present_color(color.rgb), color.a);
    return output;
}
