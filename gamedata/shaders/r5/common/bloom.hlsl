#ifndef XRAY_R5_BLOOM_HLSL
#define XRAY_R5_BLOOM_HLSL

// R4 keeps the bloom in 8-bit images of this size.
static const uint XRAY_R5_BLOOM_SIZE = 256u;

uint r5_pack_bloom(float4 color)
{
    uint4 bytes = uint4(saturate(color) * 255.0 + 0.5);
    return bytes.x | (bytes.y << 8u) | (bytes.z << 16u) | (bytes.w << 24u);
}

float4 r5_unpack_bloom(uint color)
{
    return float4(color & 0xffu, (color >> 8u) & 0xffu,
        (color >> 16u) & 0xffu, color >> 24u) / 255.0;
}

#endif
