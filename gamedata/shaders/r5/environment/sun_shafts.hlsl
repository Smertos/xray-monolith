#include "common/sun_shafts.hlsl"
#include "common/tonemap.hlsl"

// R4 combine_volumetric.ps: adds the sun shafts to everything but the UI. The pass does not
// run without them.

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_exposure StructuredBuffer<R5ExposureState> exposure;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_sunShadowData StructuredBuffer<R5SunShadowData> sunShadowData;
XRAY_R5_BINDING_sunViews StructuredBuffer<R5SunViewState> sunViews;
XRAY_R5_BINDING_sunShadow2 Texture2D<float> sunShadow2;
XRAY_R5_BINDING_materialSamplers SamplerComparisonState materialSamplers[16];

struct R5ShaftsVertexOutput
{
    float4 position : SV_Position;
    R5ShaftRays rays;
};

R5ShaftsVertexOutput vs_shafts(uint vertex : SV_VertexID)
{
    float2 ndc = float2(vertex == 2 ? 3.0 : -1.0, vertex == 1 ? 3.0 : -1.0);
    R5ShaftsVertexOutput output;
    output.rays = r5_shaft_rays(frameData[0], sunShadowData[0], ndc);
    output.position = r5_no_shafts(output.rays, sunViews[0]) ?
        float4(2.0, 2.0, 2.0, 1.0) : float4(ndc, 0.0, 1.0);
    return output;
}

struct R5ShaftsOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
};

R5ShaftsOutput ps_shafts(R5ShaftsVertexOutput input)
{
    float amount = r5_sun_shafts(input.rays, sunShadow2,
        materialSamplers[XRAY_R5_SAMPLER_SHADOW], frameData[0].sunShafts.y,
        input.position.xy, sceneDepth.Load(int3(input.position.xy, 0)));
    clip(amount - 0.00001);
    R5ShaftsOutput output;
    output.sceneColor = float4(saturate(r5_tonemap(
        amount * frameData[0].sunColor.rgb, exposure[0].applied)), 0.0);
    return output;
}
