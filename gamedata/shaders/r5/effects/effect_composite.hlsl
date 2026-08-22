#include "common/abi_types.hlsl"

XRAY_R5_BINDING_sceneColor Texture2D<float4> sceneColor;
XRAY_R5_BINDING_effectOverlay Texture2D<float4> effectOverlay;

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

struct R5CompositeOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
};

R5CompositeOutput ps_composite(R5FullscreenOutput input)
{
    int3 pixel = int3(int2(input.position.xy), 0);
    float4 scene = sceneColor.Load(pixel);
    float4 effect = effectOverlay.Load(pixel);
    R5CompositeOutput output;
    output.sceneColor = float4(
        effect.rgb + scene.rgb * (1.0 - saturate(effect.a)), 1.0);
    return output;
}
