#version 450

layout(set = 0, binding = 0) uniform sampler2D bootstrapTexture;
layout(location = 0) in vec2 inTexcoord;
layout(location = 0) out vec4 outColor;

void main()
{
    vec4 color = texture(bootstrapTexture, inTexcoord);
    if (color.a < 0.5)
        discard;
    outColor = color;
}
