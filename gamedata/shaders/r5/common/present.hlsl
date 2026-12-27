#ifndef XRAY_R5_PRESENT_HLSL
#define XRAY_R5_PRESENT_HLSL

// Set by pipeline creation when the swapchain format encodes sRGB on store.
[[vk::constant_id(0)]] const bool XRAY_R5_PRESENT_ENCODES_SRGB = false;

XRAY_R5_PUSH_CONSTANT struct R5OutputCorrection
{
    float gamma;
    float brightness;
    float contrast;
} outputCorrection;

// The brightness, contrast, and gamma of the options. R4 gives this curve to the
// monitor (xr_effgamma.cpp), so it covers the UI as well.
float3 r5_output_correction(float3 color)
{
    if (outputCorrection.gamma == 1.0 && outputCorrection.brightness == 1.0 &&
        outputCorrection.contrast == 1.0)
        return color;
    float contrast = outputCorrection.contrast * 0.5;
    float brightness = outputCorrection.brightness * 0.5;
    return saturate((contrast + 0.5) * pow(color, 1.0 / (outputCorrection.gamma + 0.00001)) +
        (brightness - 0.5) * 0.5 - contrast * 0.5 + 0.25);
}

// Every R5 color is already display-encoded, as in R4. Cancel the encoding of
// an sRGB swapchain so that the stored bytes do not depend on its format.
float3 r5_present_color(float3 color)
{
    color = r5_output_correction(saturate(color));
    if (XRAY_R5_PRESENT_ENCODES_SRGB)
        color = select(color <= 0.04045, color / 12.92,
            pow((color + 0.055) / 1.055, 2.4));
    return color;
}

#endif
