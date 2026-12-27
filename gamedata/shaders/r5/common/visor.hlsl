#ifndef XRAY_R5_VISOR_HLSL
#define XRAY_R5_VISOR_HLSL

#include "common/abi_types.hlsl"

// The glass of a gas mask or helmet: R4 gasmask_dudv.ps by LVutner with the
// reflection by ZHC, and gasmask_drops.ps, which LVutner made from "Heartfelt"
// by Martijn Steinrucken (BigWings), CC BY-NC-SA 3.0. Its noise is by Ian McEwan,
// Ashima Arts. Parts of the drops that R4 computes but never shows are left out.

// smoothstep, but it can also fall: SPIR-V does not define that.
float r5_visor_step(float from, float to, float value)
{
    float width = to - from;
    if (width == 0.0)
        return 0.0;
    float share = saturate((value - from) / width);
    return share * share * (3.0 - 2.0 * share);
}

float2 r5_visor_mod289(float2 x) { return x - floor(x * (1.0 / 289.0)) * 289.0; }
float3 r5_visor_mod289(float3 x) { return x - floor(x * (1.0 / 289.0)) * 289.0; }
float3 r5_visor_permute(float3 x) { return r5_visor_mod289((x * 34.0 + 1.0) * x); }

// Simplex noise.
float r5_visor_noise(float2 v)
{
    const float4 C = float4(0.211324865405187, 0.366025403784439,
        -0.577350269189626, 0.024390243902439);
    float2 i = floor(v + dot(v, C.yy));
    float2 x0 = v - i + dot(i, C.xx);
    float2 i1 = x0.x > x0.y ? float2(1.0, 0.0) : float2(0.0, 1.0);
    float4 x12 = x0.xyxy + C.xxzz;
    x12.xy -= i1;
    i = r5_visor_mod289(i);
    float3 p = r5_visor_permute(r5_visor_permute(i.y + float3(0.0, i1.y, 1.0)) +
        i.x + float3(0.0, i1.x, 1.0));
    float3 m = max(0.5 - float3(dot(x0, x0), dot(x12.xy, x12.xy), dot(x12.zw, x12.zw)), 0.0);
    m = m * m;
    m = m * m;
    float3 x = 2.0 * frac(p * C.www) - 1.0;
    float3 h = abs(x) - 0.5;
    float3 a0 = x - floor(x + 0.5);
    m *= 1.79284291400159 - 0.85373472095314 * (a0 * a0 + h * h);
    float3 g;
    g.x = a0.x * x0.x + h.x * x0.y;
    g.yz = a0.yz * x12.xz + h.yz * x12.yw;
    return 130.0 * dot(m, g);
}

float3 r5_visor_random(float p)
{
    float3 p3 = frac(p * float3(0.1031, 0.11369, 0.13787));
    p3 += dot(p3, p3.yzx + 19.19);
    return frac(float3((p3.x + p3.y) * p3.z, (p3.x + p3.z) * p3.y, (p3.y + p3.z) * p3.x));
}

float r5_visor_pulse(float peak, float t)
{
    return r5_visor_step(0.0, peak, t) * r5_visor_step(1.0, peak, t);
}

float r5_visor_running_drops(float2 uv, float t)
{
    const float2 Grid = float2(18.0, 4.0);
    float height = 1.0 - uv.y;
    uv.y = height + t * 0.75;
    uv.y += frac(sin(floor(uv.x * Grid.x) * 12345.564) * 7658.76);
    float2 id = floor(uv * Grid);
    float3 n = r5_visor_random(id.x * 35.2 + id.y * 2376.1);
    float2 cell = frac(uv * Grid) - float2(0.5, 0.0);

    float x = n.x - 0.5;
    x += sin(height + sin(height)) * (0.5 - abs(x)) * (n.z - 0.5);
    x *= 0.7;
    float y = (r5_visor_pulse(0.85, frac(t + n.z)) - 0.5) * 0.9 + 0.5;
    float drop = r5_visor_step(0.5, 0.0, length((cell - float2(x, y)) * float2(2.0, 9.0)));
    float above = sqrt(r5_visor_step(1.0, y, cell.y)) * r5_visor_step(-0.02, 0.02, cell.y - y);
    float2 rest = float2(x, frac(height) + cell.y - 0.5);
    return drop + r5_visor_step(0.3, 0.0, length(cell - rest)) * above;
}

float r5_visor_resting_drops(float2 uv, float t)
{
    uv *= 40.0;
    float2 id = floor(uv);
    float3 n = r5_visor_random(id.x * 107.45 + id.y * 3543.654);
    float size = length(frac(uv) - 0.5 - (n.xy - 0.5) * 0.7);
    return r5_visor_step(0.5, 0.0, size) * frac(n.z * 10.0) *
        r5_visor_pulse(0.025, frac(t + n.z));
}

float r5_visor_drops(float2 uv, float t, float amount)
{
    // The drops are not quite round.
    float turbulence = r5_visor_noise(uv * 15.0) * 0.5;
    float2 bent = saturate(uv + float2(0.35, 2.0) *
        (turbulence * float2(1.25, 1.5) - 1.5) * sin(0.1 / 3.0));
    uv = lerp(uv, bent, 0.33);
    float drops = r5_visor_resting_drops(uv, t) * r5_visor_step(-0.5, 4.0, amount) * 8.0 +
        r5_visor_running_drops(uv * 1.75, t) * r5_visor_step(0.0, 0.5, amount);
    float large = r5_visor_step(0.25, 0.75, amount);
    [branch]
    if (large > 0.0)
        drops += r5_visor_running_drops(uv, t) * large;
    return drops;
}

// Only drops above this threshold show.
float r5_visor_lens(float drops)
{
    return r5_visor_step(0.3, 1.0, drops);
}

int2 r5_visor_pixel(R5FrameData frame, float2 uv)
{
    float2 size = frame.resolutionAndInvResolution.xy;
    return int2(clamp(floor(uv * size), 0.0, size - 1.0));
}

// The color that the wearer sees at a pixel. R4 draws the cracks first and the
// drops over them, and both read whole pixels, so one pass can do both.
float3 r5_visor_color(R5FrameData frame, Texture2D<float4> cracks, Texture2D<float4> scene,
    SamplerState pointClamp, SamplerState linearClamp, int2 pixel)
{
    float2 texel = frame.resolutionAndInvResolution.zw;
    float2 uv = (float2(pixel) + 0.5) * texel;
    float amount = frame.visor.y;
    [branch]
    if (amount > 0.0)
    {
        const float2 Step = float2(0.00005, 0.0);
        float t = frame.visor.z * (frame.timeAndFrame.x + amount * 2.0) * 0.2;
        float here = r5_visor_drops(uv, t, amount);
        // Most of the glass is dry. There, a step this small cannot reach the
        // threshold, and one look instead of three is enough.
        [branch]
        if (here > 0.2)
        {
            float2 slope = float2(r5_visor_lens(r5_visor_drops(uv + Step.xy, t, amount)),
                r5_visor_lens(r5_visor_drops(uv + Step.yx, t, amount))) - r5_visor_lens(here);
            uv = (float2(r5_visor_pixel(frame, uv + slope)) + 0.5) * texel;
        }
    }

    float4 crack = cracks.SampleLevel(pointClamp, uv, 0.0);
    float2 seen = uv + (crack.xy * 2.0 - 1.0) * 0.05;
    float3 image = scene.Load(int3(r5_visor_pixel(frame, seen), 0)).rgb;
    image += crack.a * image * 0.25;

    // The scene mirrored in the left and right edges of the glass.
    float2 fromCenter = uv - 0.5;
    fromCenter.x *= frame.resolutionAndInvResolution.x * texel.y;
    float share = frame.visor.w * r5_visor_step(0.8, 1.0, length(fromCenter));
    float2 offset = seen - 0.5;
    const float Radius = 0.45;
    float reach = length(offset * float2(1.0, frame.resolutionAndInvResolution.y * texel.x));
    [branch]
    if (share > 0.0 && reach >= Radius)
    {
        const uint Samples = 16u;
        float strength = saturate((reach / Radius - 1.0) * 2.0);
        float3 mirrored = 0.0;
        [loop]
        for (uint index = 0u; index < Samples; ++index)
        {
            float scale = 1.0 - strength / 0.6 +
                0.4 * (float(index) / float(Samples - 1u)) * strength;
            mirrored += scene.SampleLevel(linearClamp, 0.5 + offset * scale, 0.0).rgb;
        }
        image = lerp(image, (image + 0.5 * mirrored / float(Samples)) / 1.5, share);
    }
    return image;
}

#endif
