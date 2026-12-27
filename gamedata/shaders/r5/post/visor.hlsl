#include "common/abi_types.hlsl"

// The glass of a helmet or a gas mask, R4 gasmask_dudv.ps and gasmask_drops.ps.
//
// The raindrops come from "Heartfelt" by Martijn Steinrucken aka BigWings, 2017,
// https://www.shadertoy.com/view/ltffzl, under the Creative Commons
// Attribution-NonCommercial-ShareAlike 3.0 Unported License. LVutner changed them
// for Anomaly, with distortion functions by Meltac and 2D noise by Ian McEwan,
// Ashima Arts. The reflection on the glass is by ZHC.

#ifdef XRAY_R5_BINDING_sceneCopy
XRAY_R5_BINDING_sceneCopy Texture2D<float4> sceneCopy;
XRAY_R5_BINDING_cracks Texture2D<float4> cracks;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
#else
XRAY_R5_BINDING_sceneColor Texture2D<float4> sceneColor;
#endif
XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;

struct R5FullscreenOutput
{
    float4 position : SV_Position;
};

// Without a visor no pixel is drawn.
R5FullscreenOutput vs_visor(uint vertex : SV_VertexID)
{
    R5FullscreenOutput output;
    output.position = float4(vertex == 2 ? 3.0 : -1.0,
        vertex == 1 ? 3.0 : -1.0, 0.0, 1.0);
    if (frameData[0].visor.x == 0.0)
        output.position = float4(2.0, 2.0, 2.0, 1.0);
    return output;
}

#ifdef XRAY_R5_COLOR_OUTPUT_sceneCopy
struct R5CopyOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneCopy float4 sceneCopy : SV_Target0;
};

R5CopyOutput ps_copy(R5FullscreenOutput input)
{
    R5CopyOutput output;
    output.sceneCopy = sceneColor.Load(int3(input.position.xy, 0));
    return output;
}
#else
float3 r5_wrap_289(float3 value)
{
    return value - floor(value * (1.0 / 289.0)) * 289.0;
}

float3 r5_permute(float3 value)
{
    return r5_wrap_289((value * 34.0 + 1.0) * value);
}

float r5_simplex_noise(float2 position)
{
    const float4 c = float4(0.211324865405187, 0.366025403784439,
        -0.577350269189626, 0.024390243902439);
    float2 cell = floor(position + dot(position, c.yy));
    float2 first = position - cell + dot(cell, c.xx);
    float2 middle = first.x > first.y ? float2(1.0, 0.0) : float2(0.0, 1.0);
    float4 others = first.xyxy + c.xxzz;
    others.xy -= middle;
    cell = r5_wrap_289(float3(cell, 0.0)).xy;
    float3 hash = r5_permute(r5_permute(cell.y + float3(0.0, middle.y, 1.0)) +
        cell.x + float3(0.0, middle.x, 1.0));
    float3 weight = max(0.5 - float3(dot(first, first),
        dot(others.xy, others.xy), dot(others.zw, others.zw)), 0.0);
    weight *= weight;
    weight *= weight;
    float3 x = 2.0 * frac(hash * c.www) - 1.0;
    float3 height = abs(x) - 0.5;
    float3 slope = x - floor(x + 0.5);
    weight *= 1.79284291400159 - 0.85373472095314 * (slope * slope + height * height);
    float3 gradient;
    gradient.x = slope.x * first.x + height.x * first.y;
    gradient.yz = slope.yz * others.xz + height.yz * others.yw;
    return 130.0 * dot(weight, gradient);
}

float3 r5_drop_hash(float seed)
{
    float3 value = frac(seed.xxx * float3(0.1031, 0.11369, 0.13787));
    value += dot(value, value.yzx + 19.19);
    return frac(float3((value.x + value.y) * value.z,
        (value.x + value.z) * value.y, (value.y + value.z) * value.x));
}

// Rises until b, then falls until 1.
float r5_drop_wave(float b, float time)
{
    return smoothstep(0.0, b, time) * smoothstep(1.0, b, time);
}

float r5_running_drops(float2 uv, float time)
{
    uv.y = 1.0 - uv.y;
    float height = uv.y;
    uv.y += time * 0.75;
    const float2 grid = float2(18.0, 4.0);
    uv.y += frac(sin(floor(uv.x * grid.x) * 12345.564) * 7658.76);
    float2 id = floor(uv * grid);
    float3 hash = r5_drop_hash(id.x * 35.2 + id.y * 2376.1);
    float2 place = frac(uv * grid) - float2(0.5, 0.0);

    float x = hash.x - 0.5;
    x += sin(height + sin(height)) * (0.5 - abs(x)) * (hash.z - 0.5);
    x *= 0.7;
    float y = (r5_drop_wave(0.85, frac(time + hash.z)) - 0.5) * 0.9 + 0.5;
    float drop = smoothstep(0.5, 0.0, length((place - float2(x, y)) * float2(2.0, 9.0)));

    // Small drops stay behind on the way of the large one.
    float behind = sqrt(smoothstep(1.0, y, place.y)) *
        smoothstep(-0.02, 0.02, place.y - y);
    float2 left = float2(x, frac(height) + place.y - 0.5);
    return drop + smoothstep(0.3, 0.0, length(place - left)) * behind;
}

float r5_resting_drops(float2 uv, float time)
{
    uv *= 40.0;
    float2 id = floor(uv);
    float3 hash = r5_drop_hash(id.x * 107.45 + id.y * 3543.654);
    float reach = length(frac(uv) - 0.5 - (hash.xy - 0.5) * 0.7);
    return smoothstep(0.5, 0.0, reach) * frac(hash.z * 10.0) *
        r5_drop_wave(0.025, frac(time + hash.z));
}

// The water on the glass.
float r5_drops(float2 uv, float amount, float time)
{
    float noise = r5_simplex_noise(uv * 15.0) * 0.5;
    float2 turbulence = (float2(1.25, 1.5) * noise - 1.5) * sin(0.1 / 3.0);
    uv = lerp(uv, saturate(uv + float2(0.35, 2.0) * turbulence), 0.33);
    float water = r5_resting_drops(uv, time) * smoothstep(-0.5, 4.0, amount) * 8.0 +
        r5_running_drops(uv, time) * smoothstep(0.25, 0.75, amount) +
        r5_running_drops(uv * 1.75, time) * smoothstep(0.0, 0.5, amount);
    return smoothstep(0.3, 1.0, water);
}

// R4 reads single pixels, also between them and beyond the edge.
int2 r5_visor_pixel(float2 uv)
{
    int2 size = int2(frameData[0].resolutionAndInvResolution.xy);
    return clamp(int2(floor(uv * float2(size))), int2(0, 0), size - 1);
}

// The scene again at the edge of the glass, turned and stretched.
float3 r5_visor_reflection(float3 image, float2 uv)
{
    const float radius = 0.45;
    const int samples = 16;
    float2 resolution = frameData[0].resolutionAndInvResolution.xy;
    float reach = length((uv - 0.5) * float2(1.0, resolution.y / resolution.x));
    if (reach < radius)
        return image;
    float spread = saturate((reach / radius - 1.0) * 2.0);
    float3 reflected = 0.0;
    for (int index = 0; index != samples; ++index)
    {
        float scale = 1.0 - spread / 0.6 +
            0.4 * (float(index) / float(samples - 1)) * spread;
        reflected += sceneCopy.SampleLevel(materialSamplers[XRAY_R5_SAMPLER_CLAMP],
            (uv - 0.5) * scale + 0.5, 0.0).rgb;
    }
    return (image + 0.5 * reflected / float(samples)) / 1.5;
}

struct R5VisorOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
};

R5VisorOutput ps_visor(R5FullscreenOutput input)
{
    R5FrameData frame = frameData[0];
    float2 texel = frame.resolutionAndInvResolution.zw;
    float2 uv = (floor(input.position.xy) + 0.5) * texel;
    // The drops of R4 are a second pass, which moves whole pixels of the first.
    [branch]
    if (frame.visor.z > 0.0)
    {
        const float nudge = 0.00005;
        float water = r5_drops(uv, frame.visor.z, frame.visor.w);
        uv += float2(
            r5_drops(uv + float2(nudge, 0.0), frame.visor.z, frame.visor.w),
            r5_drops(uv + float2(0.0, nudge), frame.visor.z, frame.visor.w)) - water;
        uv = (float2(r5_visor_pixel(uv)) + 0.5) * texel;
    }

    uint2 size;
    cracks.GetDimensions(size.x, size.y);
    float4 glass = cracks.Load(int3(uv * float2(size), 0));
    float2 refracted = uv + (glass.xy * 2.0 - 1.0) * 0.05;
    float3 image = sceneCopy.Load(int3(r5_visor_pixel(refracted), 0)).rgb;
    image += glass.w * image * 0.25;
    if (frame.visor.y != 0.0)
    {
        float2 resolution = frame.resolutionAndInvResolution.xy;
        float edge = smoothstep(0.8, 1.0,
            length((uv - 0.5) * float2(resolution.x / resolution.y, 1.0)));
        [branch]
        if (edge > 0.0)
            image = lerp(image, r5_visor_reflection(image, refracted), edge);
    }

    R5VisorOutput output;
    output.sceneColor = float4(image, 1.0);
    return output;
}
#endif
