#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - damage marks on airframes (positions are camera relative).
#include "common.glsl"
layout(location = 0) in vec3 inPos;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec3 inInfo; // kind, seed, alpha
layout(location = 0) out vec3 vRel;
layout(location = 1) out vec2 vUv;
layout(location = 2) out vec3 vInfo;
void main() {
    // Pull the quad a little toward the camera so that it never fights with the skin below it.
    vRel = inPos * 0.9985;
    vUv = inUv;
    vInfo = inInfo;
    gl_Position = u.viewProj * vec4(vRel, 1.0);
}
