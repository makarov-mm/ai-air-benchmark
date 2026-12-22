#version 450

layout(location = 0) in vec2 inPosPx;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec4 inColor;

layout(location = 0) out vec2 outUv;
layout(location = 1) out vec4 outColor;

layout(push_constant) uniform UiPush {
    vec4 screenSize; // xy = width, height, zw = 2/width, 2/height
} pc;

void main() {
    outUv = inUv;
    outColor = inColor;
    vec2 ndc = vec2(inPosPx.x * pc.screenSize.z - 1.0, inPosPx.y * pc.screenSize.w - 1.0);
    gl_Position = vec4(ndc, 0.0, 1.0);
}
