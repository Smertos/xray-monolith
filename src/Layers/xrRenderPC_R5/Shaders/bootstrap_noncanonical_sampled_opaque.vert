#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec2 inTexcoord;

layout(push_constant) uniform PushConstants
{
    mat4 mvp;
} pushConstants;

layout(location = 0) out vec2 outTexcoord;

void main()
{
    gl_Position = pushConstants.mvp * vec4(inPosition, 1.0);
    outTexcoord = inTexcoord;
}
