#version 450
#include "common.glsl"

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inTangent;
layout(location = 3) in vec2 inUV;
layout(location = 4) in vec4 inColor;

layout(push_constant) uniform OceanPC {
    mat4 model;          // Translated to camera XZ snapped on coarse step
    vec4 params;
    vec4 extra;
} pc;

layout(location = 0) out vec3 outWorldPos;

void main() {
    vec3 wp = (pc.model * vec4(inPos, 1.0)).xyz;
    float dist = length(wp.xz - g.cameraPosTime.xz);
    float t = g.cameraPosTime.w;

    // Subtle multi-wave vertical swell near camera, tapering smoothly to zero at distance for zero shimmer
    float swellFade = 1.0 - smoothstep(250.0, 2800.0, dist);
    float w1 = sin(wp.z * 0.065 - t * 1.45 + wp.x * 0.022) * 0.34;
    float w2 = sin(wp.x * 0.092 + wp.z * 0.048 - t * 1.85) * 0.20;
    wp.y = (w1 + w2) * swellFade;

    outWorldPos = wp;
    gl_Position = g.viewProj * vec4(wp, 1.0);
}
