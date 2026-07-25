#version 450

layout(input_attachment_index = 0, set = 0, binding = 0) uniform subpassInput gbuffer_albedo;
layout(location = 0) out vec4 out_color;

void main()
{
    vec4 albedo = subpassLoad(gbuffer_albedo);
    // Temporary unlit visualization until the R4 lighting/combine pass is ported.
    // Lift dark base-color values so transform and material parity can be debugged.
    out_color = vec4(sqrt(max(albedo.rgb, vec3(0.0))), 1.0);
}
