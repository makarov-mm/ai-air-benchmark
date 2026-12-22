#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - aircraft and detached airframe sections: every vertex follows the matrix of its part.
#include "common.glsl"
layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec4 inColor;
layout(location = 4) in uint inPart;
layout(set = 1, binding = 0, std140) uniform Parts { mat4 m[48]; vec4 info; vec4 info2; } parts;
layout(location = 0) out vec3 vRel;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out vec2 vUv;
layout(location = 3) out vec4 vColor;
layout(location = 4) out vec3 vLocal;
void main() {
    mat4 M = parts.m[inPart];
    vec4 r = M * vec4(inPos, 1.0);
    vRel = r.xyz;
    vNormal = mat3(M) * inNormal;
    vUv = inUv;
    vColor = inColor;
    vLocal = inPos;
    // Hidden parts have a zero matrix and collapse to a degenerate point.
    gl_Position = r.w > 0.5 ? u.viewProj * vec4(vRel, 1.0) : vec4(0.0, 0.0, 0.0, 1.0);
}
