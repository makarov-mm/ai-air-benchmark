#version 450

layout(location = 0) in vec2 inPosPx; // Screen pixels [0..W, 0..H]
layout(location = 1) in vec2 inUV;
layout(location = 2) in vec4 inColor;

layout(push_constant) uniform HudPC {
    vec2 invScreenSize; // (1/W, 1/H)
    float useFontTex;   // >0.5 samples font atlas alpha, <=0.5 solid color
    float pad;
} pc;

layout(location = 0) out vec2 outUV;
layout(location = 1) out vec4 outColor;

void main() {
    vec2 ndc = inPosPx * pc.invScreenSize * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
    outUV = inUV;
    outColor = inColor;
}
