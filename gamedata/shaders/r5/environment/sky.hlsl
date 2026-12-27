#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/tonemap.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_exposure StructuredBuffer<R5ExposureState> exposure;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_sky0 TextureCube<float4> sky0;
XRAY_R5_BINDING_sky1 TextureCube<float4> sky1;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];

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

// R4 draws the sky on a box whose sides map the horizon to the bottom of the
// cubemap: texture height is 2y - 1 above the horizon and about -1 below it.
float3 r5_sky_box_direction(float3 direction)
{
    float3 box = direction /
        max(max(abs(direction.x), abs(direction.y)), abs(direction.z));
    box.y = box.y >= 0.0 ? box.y * 2.0 - 1.0 : box.y * 0.01 - 1.0;
    return box;
}

struct R5SkyOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
};

R5SkyOutput ps_sky(R5FullscreenOutput input)
{
    int2 pixel = int2(input.position.xy);
    R5FrameData frame = frameData[0];
    float2 uv = input.position.xy * frame.resolutionAndInvResolution.zw;
    float2 ndc = uv * 2.0 - 1.0;
    float depth = sceneDepth.Load(int3(pixel, 0));
    // The cloud pass blends fogged geometry over this, so it is also needed
    // behind any pixel the fog reaches.
    float4 color = float4(0.0, 0.0, 0.0, 1.0);
    if (r5_is_sky(depth) || r5_fog_factor(frame, ndc, depth) > 0.0)
    {
        float3 direction = normalize(
            r5_unproject(frame.inverseViewProjection, ndc, 1.0) -
            frame.cameraPosition.xyz);
        float angle = -frame.skyRotationAndPadding.x;
        float sine;
        float cosine;
        sincos(angle, sine, cosine);
        direction = float3(cosine * direction.x + sine * direction.z,
            direction.y, -sine * direction.x + cosine * direction.z);
        direction = r5_sky_box_direction(direction);
        float3 first = sky0.SampleLevel(
            materialSamplers[0], direction, 0.0).rgb;
        float3 second = sky1.SampleLevel(
            materialSamplers[0], direction, 0.0).rgb;
        float weight = saturate(frame.skyColorAndWeight.w);
        color = float4(r5_tonemap(lerp(first, second, weight) *
            frame.skyColorAndWeight.rgb * 1.7, exposure[0].applied), 1.0);
    }

    R5SkyOutput output;
    output.sceneColor = color;
    return output;
}
