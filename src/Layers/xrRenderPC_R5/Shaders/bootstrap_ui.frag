#version 450

layout(set = 0, binding = 0) uniform sampler2D bootstrapTexture;
layout(location = 0) in vec2 inTexcoord;
layout(location = 1) in vec4 inColor;
layout(location = 0) out vec4 outColor;

void main()
{
    outColor = texture(bootstrapTexture, inTexcoord) * inColor;
}
