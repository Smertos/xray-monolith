#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/tonemap.hlsl"
#include "common/view_ray.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_exposure StructuredBuffer<R5ExposureState> exposure;
XRAY_R5_BINDING_sky0 TextureCube<float4> sky0;
XRAY_R5_BINDING_sky1 TextureCube<float4> sky1;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_cloud0 Texture2D<float4> cloud0;
XRAY_R5_BINDING_cloud1 Texture2D<float4> cloud1;
XRAY_R5_BINDING_sunDisc Texture2D<float4> sunDisc;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];

struct R5CloudVertexOutput
{
    float4 position : SV_Position;
    // The ray of r5_view_ray in the space of the cloud dome, and how it changes to the
    // next pixel.
    noperspective float3 ray : TEXCOORD0;
    nointerpolation float3 raySlope : TEXCOORD1;
    nointerpolation float3 rayDx : TEXCOORD2;
    nointerpolation float3 rayDy : TEXCOORD3;
    // Turns the depth into the scale of the ray, and the distance into the fog.
    nointerpolation float2 depthRow : TEXCOORD4;
    nointerpolation float2 fogOfDistance : TEXCOORD5;
    // The mip level of both clouds where "local" moves by 1 from pixel to pixel.
    nointerpolation float2 cloudLevels : TEXCOORD6;
};

// How often the textures of the clouds repeat.
static const float2 R5_CLOUD_REPEATS = float2(0.7, 2.8);

// R4 renders a unit hemisphere scaled by (10, 0.4, 10). This is a tenth of the scale, so
// that x and z need none.
static const float R5_DOME_HEIGHT = 0.04;

// The sky turns around the vertical axis. In this space the dome is a sphere around the
// camera, and where the ray meets it is the local position of a vertex of R4.
float3 r5_to_dome(R5FrameData frame, float3 direction)
{
    float sine;
    float cosine;
    sincos(-frame.skyRotationAndPadding.x, sine, cosine);
    return float3(cosine * direction.x + sine * direction.z,
        direction.y / R5_DOME_HEIGHT, -sine * direction.x + cosine * direction.z);
}

// Below half a step of the 8-bit image nobody sees the sky behind the fog. The share of the
// sky is the square of the fog.
static const float R5_SKY_SHARE = 0.5 / 255.0;

// The depth where the fog begins to show the sky. The depth test leaves out what is nearer.
float r5_sky_depth(R5FrameData frame)
{
    float2 fog = r5_fog_line(frame);
    if (fog.x <= 0.0)
        return 1.0;
    // The fog counts the distance, which is longest in the corners of the view.
    float longest = 0.0;
    [unroll]
    for (uint corner = 0u; corner < 4u; ++corner)
    {
        longest = max(longest, length(r5_view_ray(frame, frame.inverseViewProjection,
            float2(corner & 1u, corner >> 1u) * 2.0 - 1.0)));
    }
    // A little nearer, for the rounding. The pixel shader looks again.
    float viewDepth = 0.99 * (sqrt(R5_SKY_SHARE) - fog.y) / (fog.x * longest);
    float2 last = frame.inverseViewProjection[3].zw;
    if (viewDepth <= 0.0 || last.x <= 0.0)
        return 0.0;
    return saturate(1.0 - (1.0 / viewDepth - last.y) / last.x);
}

R5CloudVertexOutput vs_clouds(uint vertex : SV_VertexID)
{
    R5FrameData frame = frameData[0];
    float2 ndc = float2(vertex == 2 ? 3.0 : -1.0, vertex == 1 ? 3.0 : -1.0);
    R5CloudVertexOutput output;
    output.position = float4(ndc, r5_sky_depth(frame), 1.0);
    float4x4 toWorld = frame.inverseViewProjection;
    float2 pixel = 2.0 * frame.resolutionAndInvResolution.zw;
    output.ray = r5_to_dome(frame, r5_view_ray(frame, toWorld, ndc));
    output.raySlope = r5_to_dome(frame, r5_view_ray_slope(frame, toWorld));
    output.rayDx = r5_to_dome(frame,
        float3(toWorld[0][0], toWorld[1][0], toWorld[2][0]) * pixel.x);
    output.rayDy = r5_to_dome(frame,
        float3(toWorld[0][1], toWorld[1][1], toWorld[2][1]) * pixel.y);
    output.depthRow = toWorld[3].zw;
    output.fogOfDistance = r5_fog_line(frame);
    float2 sizes;
    float height;
    cloud0.GetDimensions(sizes.x, height);
    cloud1.GetDimensions(sizes.y, height);
    output.cloudLevels = log2(sizes * R5_CLOUD_REPEATS);
    return output;
}

// Alpha is the share of the sky, which the blending takes.
struct R5CloudOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
    XRAY_R5_COLOR_OUTPUT_brightColor float4 brightColor : SV_Target1;
};

// effects_sun.ps. R4 blends the sun between the sky and the clouds, and keeps it
// out of the bright image.
float3 r5_sun_disc(R5FrameData frame, float2 ndc)
{
    float2 offset = (ndc - frame.sunDisc.xy) / frame.sunDisc.zw;
    float2 uv = float2(0.5 - 0.5 * offset.x, 0.5 + 0.5 * offset.y);
    // The gradients stay valid, because every pixel of a quad computes the same.
    float2 gradient = 0.5 * abs(2.0 * frame.resolutionAndInvResolution.zw /
        frame.sunDisc.zw);
    if (any(abs(offset) > 1.0))
        return 0.0;
    float4 source = saturate(sunDisc.SampleGrad(materialSamplers[XRAY_R5_SAMPLER_LINEAR], uv,
        float2(gradient.x, 0.0), float2(0.0, gradient.y)) * frame.sunDiscColor);
    return source.rgb * source.a;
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

// Of the blended sky cubes before any fog, in the range of the bright image.
float3 r5_sky_color(R5FrameData frame, float3 direction, float scale)
{
    direction = r5_sky_box_direction(direction);
    float3 light = lerp(sky0.SampleLevel(materialSamplers[0], direction, 0.0).rgb,
        sky1.SampleLevel(materialSamplers[0], direction, 0.0).rgb,
        saturate(frame.skyColorAndWeight.w));
    return r5_tonemap(light * frame.skyColorAndWeight.rgb * 1.7, scale);
}

float3 r5_add_clouds(R5FrameData frame, float3 color, R5CloudVertexOutput input, float scale)
{
    if (frame.cloudsColor.a <= 0.0001 || input.ray.y <= 0.0)
        return color;
    float shorten = rsqrt(dot(input.ray, input.ray));
    float3 local = input.ray * shorten;
    // How far "local" moves to the next pixel: the derivatives of the normalized ray.
    // Those of the hardware need all four pixels, and SampleGrad is slow.
    float2 dx = input.rayDx.xz - local.xz * dot(local, input.rayDx);
    float2 dy = input.rayDy.xz - local.xz * dot(local, input.rayDy);
    float2 levels = input.cloudLevels +
        0.5 * log2(max(dot(dx, dx), dot(dy, dy)) * shorten * shorten);
    // The wind directions reach R4's clouds.vs in an unswizzled D3DCOLOR, which
    // exchanges the x of one with the y of the other.
    const float2 direction0 = float2(0.38268343, 0.70710678);
    const float2 direction1 = float2(-0.92387953, -0.70710678);
    float time = frame.timeAndFrame.x;
    // R4 draws the sky without anisotropy.
    SamplerState linearSampler = materialSamplers[XRAY_R5_SAMPLER_LINEAR];
    // Clouds are not tone mapped; their light only takes the scale.
    float4 clouds = frame.cloudsColor * (
        cloud0.SampleLevel(linearSampler, local.xz * R5_CLOUD_REPEATS.x +
            direction0 * time * 0.01, levels.x) +
        cloud1.SampleLevel(linearSampler, local.xz * R5_CLOUD_REPEATS.y +
            direction1 * time * 0.005, levels.y));
    // The 25th power of the height.
    float power2 = local.y * local.y;
    float power8 = power2 * power2 * power2 * power2;
    clouds.a *= power8 * power8 * power8 * local.y;
    return lerp(color, saturate(clouds.rgb * scale), saturate(clouds.a));
}

// R4 draws sky and clouds first, then blends combine_1 over them with the squared
// fog factor, so distant geometry dissolves into the actual sky. Fog is mixed before
// tone mapping, the sky after it. Here the lighting comes first, and the sky covers only
// the pixels that show it.
R5CloudOutput ps_clouds(R5CloudVertexOutput input)
{
    R5FrameData frame = frameData[0];
    float depth = sceneDepth.Load(int3(input.position.xy, 0));
    bool isSky = r5_is_sky(depth);
    float share = 1.0;
    [branch]
    if (!isSky)
    {
        // HUD pixels are a few millimetres away here, so they stay clear.
        float3 ray = input.ray + input.raySlope * (1.0 - depth);
        ray.y *= R5_DOME_HEIGHT;
        float viewDistance = length(ray) /
            (input.depthRow.x * (1.0 - depth) + input.depthRow.y);
        float fog = saturate(viewDistance * input.fogOfDistance.x + input.fogOfDistance.y);
        share = fog * fog;
    }
    if (share <= R5_SKY_SHARE)
        discard;

    float scale = exposure[0].applied;
    float3 sky = r5_sky_color(frame,
        float3(input.ray.x, input.ray.y * R5_DOME_HEIGHT, input.ray.z), scale);
    R5CloudOutput output;
    // sky2.ps divides the tone-mapped sky; clouds do not reach this image.
    output.brightColor = float4(saturate(sky / XRAY_R5_BRIGHT_RANGE), share);
    sky = saturate(sky);
    if (isSky && frame.sunDiscColor.a > 0.0)
        sky = saturate(sky + r5_sun_disc(frame,
            input.position.xy * frame.resolutionAndInvResolution.zw * 2.0 - 1.0));
    output.sceneColor = float4(r5_add_clouds(frame, sky, input, scale), share);
    return output;
}
