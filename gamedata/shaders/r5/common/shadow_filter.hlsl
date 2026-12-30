#ifndef XRAY_R5_SHADOW_FILTER_HLSL
#define XRAY_R5_SHADOW_FILTER_HLSL

// The lit share of a square of 2x2 texels around a receiver, from 3x3 texels. The outer
// ones count by the part that lies inside, so the edge of a shadow has no steps. The taps
// stay between the first and the last texel of the map.
float r5_shadow_nine_texels(Texture2D<float> shadowMap, float2 position, int2 first,
    int2 last, float receiverDepth)
{
    int2 center = int2(position);
    float2 share = position - float2(center);
    float visibility = 0.0;
    // Row by row, because nine reads at once need many registers.
    [loop]
    for (int y = -1; y <= 1; ++y)
    {
        float3 blockers;
        [unroll]
        for (int x = -1; x <= 1; ++x)
        {
            int2 tap = clamp(center + int2(x, y), first, last);
            blockers[x + 1] = shadowMap.Load(int3(tap, 0));
        }
        float row = y == 0 ? 1.0 : (y < 0 ? 1.0 - share.y : share.y);
        visibility += row * dot(float3(1.0 - share.x, 1.0, share.x),
            step(receiverDepth, blockers));
    }
    return visibility / 4.0;
}

// The same between the four nearest texels: sample_hw_pcf of R4.
float r5_shadow_four_texels(Texture2D<float> shadowMap, float2 position, int2 first,
    int2 last, float receiverDepth)
{
    position -= 0.5;
    int2 low = int2(floor(position));
    float2 share = position - float2(low);
    float4 blockers = float4(
        shadowMap.Load(int3(clamp(low, first, last), 0)),
        shadowMap.Load(int3(clamp(low + int2(1, 0), first, last), 0)),
        shadowMap.Load(int3(clamp(low + int2(0, 1), first, last), 0)),
        shadowMap.Load(int3(clamp(low + int2(1, 1), first, last), 0)));
    float4 lit = step(receiverDepth, blockers);
    return lerp(lerp(lit.x, lit.y, share.x), lerp(lit.z, lit.w, share.x), share.y);
}

// The four texels at once, for a whole map. It needs a sampler that does not
// filter, because a device need not be able to filter this format.
float r5_shadow_gather(Texture2D<float> shadowMap, SamplerState pointClamp,
    float2 size, float2 uv, float receiverDepth)
{
    float4 lit = step(receiverDepth, shadowMap.GatherRed(pointClamp, uv));
    float2 share = frac(uv * size - 0.5);
    return lerp(lerp(lit.w, lit.z, share.x), lerp(lit.x, lit.y, share.x), share.y);
}

static const float2 R5_POISSON_DISK[32] = {
    float2(0.0617981, 0.07294159), float2(0.6470215, 0.7474022),
    float2(-0.5987766, -0.7512833), float2(-0.693034, 0.6913887),
    float2(0.6987045, -0.6843052), float2(-0.9402866, 0.04474335),
    float2(0.8934509, 0.07369385), float2(0.1592735, -0.9686295),
    float2(-0.05664673, 0.995282), float2(-0.1203411, -0.1301079),
    float2(0.1741608, -0.1682285), float2(-0.09369049, 0.3196758),
    float2(0.185363, 0.3213367), float2(-0.1493771, -0.3147511),
    float2(0.4452095, 0.2580113), float2(-0.1080467, -0.5329178),
    float2(0.1604507, 0.5460774), float2(-0.4037193, -0.2611179),
    float2(0.5947998, -0.2146744), float2(0.3276062, 0.9244621),
    float2(-0.6518704, -0.2503952), float2(-0.3580975, 0.2806469),
    float2(0.8587891, 0.4838005), float2(-0.1596546, -0.8791054),
    float2(-0.3096867, 0.5588146), float2(-0.5128918, 0.1448544),
    float2(0.8581337, -0.424046), float2(0.1562584, -0.5610626),
    float2(-0.7647934, 0.2709858), float2(-0.3090832, 0.9020988),
    float2(0.3935608, 0.4609676), float2(0.3929337, -0.5010948)
};

#endif
