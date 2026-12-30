#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/tonemap.hlsl"
#include "common/view_ray.hlsl"

// R4 accum_volumetric_sun.ps and combine_volumetric.ps: adds the sun shafts to
// everything but the UI, and to the image that the exposure follows. The pass does not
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
    // The ray of r5_view_ray in the last shadow map, for the world and for the hands.
    noperspective float3 ray : TEXCOORD0;
    noperspective float3 handRay : TEXCOORD1;
    nointerpolation float3 raySlope : TEXCOORD2;
    nointerpolation float3 handRaySlope : TEXCOORD3;
    nointerpolation float4 depthRows : TEXCOORD4;
    // The place of the camera in the map.
    nointerpolation float3 start : TEXCOORD5;
    nointerpolation float density : TEXCOORD6;
    nointerpolation uint hasMap : TEXCOORD7;
};

R5ShaftsVertexOutput vs_shafts(uint vertex : SV_VertexID)
{
    R5FrameData frame = frameData[0];
    R5SunShadowData shadow = sunShadowData[0];
    float2 ndc = float2(vertex == 2 ? 3.0 : -1.0, vertex == 1 ? 3.0 : -1.0);
    // The map looks along parallel rays, so the way through it is a straight line.
    float3 toMap = float3(0.5, 0.5, 1.0);
    float3x3 turn = (float3x3)shadow.viewProjection2;
    float4x4 toWorld = frame.inverseViewProjection;
    float4x4 handToWorld = frame.inverseHudViewProjection;
    R5ShaftsVertexOutput output;
    output.position = float4(ndc, 0.0, 1.0);
    output.ray = mul(turn, r5_view_ray(frame, toWorld, ndc)) * toMap;
    output.raySlope = mul(turn, r5_view_ray_slope(frame, toWorld)) * toMap;
    // The matrix of the hands starts at the camera.
    output.handRay = mul(turn, mul(handToWorld, float4(ndc, 0.0, 1.0)).xyz) * toMap;
    output.handRaySlope = mul(turn,
        float3(handToWorld[0][2], handToWorld[1][2], handToWorld[2][2])) * toMap;
    output.depthRows = r5_depth_rows(frame);
    output.start = mul(shadow.viewProjection2, float4(frame.cameraPosition.xyz, 1.0)).xyz *
        toMap + float3(0.5, 0.5, shadow.depthBias.z);
    // More toward the sun.
    output.density = frame.sunShafts.x * (0.6 - 0.4 * dot(
        normalize(frame.sunDirection.xyz), normalize(frame.viewProjection[3].xyz)));
    output.hasMap = shadow.settings.x & 4u;
    // The whole picture shows a closed room, without shafts; see r5_sun_shadow.
    if (output.hasMap != 0u && sunViews[0].seesSky == 0u)
        output.position = float4(2.0, 2.0, 2.0, 1.0);
    return output;
}

// How much of the sun the air between the camera and a surface scatters, from 0 to 1.
float r5_sun_shafts(R5ShaftsVertexOutput input, float depth)
{
    bool isHand = r5_depth_domain(depth) != XRAY_R5_DRAW_DOMAIN_WORLD;
    float viewDepth = r5_view_depth(input.depthRows, depth);
    depth = r5_drawn_depth(depth);
    float3 way = viewDepth * (isHand ?
        input.handRay + input.handRaySlope * (1.0 - depth) :
        input.ray + input.raySlope * (1.0 - depth));
    float count = frameData[0].sunShafts.y;
    // R4 reads a random texture here, also between -1 and 1.
    float jitter = 2.0 * frac(52.9829189 *
        frac(dot(input.position.xy, float2(0.06711056, 0.00583715)))) - 1.0;
    float stride = (count - jitter) / (count * count);
    // R4 leaves out what is nearer than 0.3 m.
    float nearest = 0.3 / viewDepth;
    float part = 1.0;
    float visible = 0.0;
    // The number of samples is 15, 25 or 30.
    const float Together = 5.0;
    [loop]
    for (float index = 0.0; index < count; index += Together)
    {
        [unroll]
        for (float sample = 0.0; sample < Together; sample += 1.0)
        {
            float here = part - sample * stride;
            // sample_hw_pcf of R4. Beyond the edge of the map its last texel counts.
            float3 place = input.start + way * here;
            float lit = sunShadow2.SampleCmpLevelZero(
                materialSamplers[XRAY_R5_SAMPLER_SHADOW], place.xy, saturate(place.z));
            visible += here > nearest ? lit : 0.0;
        }
        part -= Together * stride;
    }
    return visible / count;
}

struct R5ShaftsOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
    XRAY_R5_COLOR_OUTPUT_brightColor float4 brightColor : SV_Target1;
};

R5ShaftsOutput ps_shafts(R5ShaftsVertexOutput input)
{
    float depth = sceneDepth.Load(int3(input.position.xy, 0));
    float amount = 1.0;
    [branch]
    if (!r5_is_sky(depth) && input.hasMap != 0u)
        amount = r5_sun_shafts(input, depth);
    amount *= input.density;
    clip(amount - 0.00001);
    float3 light = amount * frameData[0].sunColor.rgb;
    float scale = exposure[0].applied;
    R5ShaftsOutput output;
    output.sceneColor = float4(saturate(r5_tonemap(light, scale)), 0.0);
    output.brightColor = float4(saturate(light * scale / XRAY_R5_BRIGHT_RANGE), 0.0);
    return output;
}
