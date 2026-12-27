#ifndef XRAY_R5_PRESENT_HLSL
#define XRAY_R5_PRESENT_HLSL

// Set by pipeline creation when the swapchain format encodes sRGB on store.
[[vk::constant_id(0)]] const bool XRAY_R5_PRESENT_ENCODES_SRGB = false;

// Every R5 color is already display-encoded, as in R4. Cancel the encoding of
// an sRGB swapchain so that the stored bytes do not depend on its format.
float3 r5_present_color(float3 color)
{
    color = saturate(color);
    if (XRAY_R5_PRESENT_ENCODES_SRGB)
        color = select(color <= 0.04045, color / 12.92,
            pow((color + 0.055) / 1.055, 2.4));
    return color;
}

#endif
