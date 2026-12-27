#include "common/abi_types.hlsl"
#include "common/tonemap.hlsl"

// R4 combine_volumetric.ps: adds the sun shafts to everything but the UI.

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_exposure StructuredBuffer<R5ExposureState> exposure;
XRAY_R5_BINDING_shafts Texture2D<float4> shafts;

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

struct R5ShaftsOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
    XRAY_R5_DESTINATION_FACTOR_sceneColor float4 destinationFactor : SV_Target1;
};

R5ShaftsOutput ps_shafts(R5FullscreenOutput input)
{
    float amount = shafts.Load(int3(input.position.xy, 0)).a;
    clip(amount - 0.00001);
    R5ShaftsOutput output;
    output.sceneColor = float4(saturate(r5_tonemap(
        amount * frameData[0].sunColor.rgb, exposure[0].applied)), 0.0);
    output.destinationFactor = 1.0;
    return output;
}
