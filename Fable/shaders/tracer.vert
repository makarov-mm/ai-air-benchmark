#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - tracer rounds and rocket flames as glowing streaks facing the camera.
#include "common.glsl"
layout(location = 0) in vec4 inA;     // tail (camera relative), half width
layout(location = 1) in vec4 inB;     // head, glow
layout(location = 2) in vec4 inColor;
layout(location = 0) out vec3 vRel;
layout(location = 1) out vec2 vUv;    // x across (-1..1), y along (0 tail .. 1 head)
layout(location = 2) out vec4 vColor;
void main() {
    const vec2 corners[6] = vec2[6](vec2(-1.0, 0.0), vec2(1.0, 0.0), vec2(1.0, 1.0), vec2(-1.0, 0.0), vec2(1.0, 1.0), vec2(-1.0, 1.0));
    vec2 c = corners[gl_VertexIndex];
    vec3 axis = inB.xyz - inA.xyz;
    float len = max(length(axis), 1e-4);
    vec3 dir = axis / len;
    vec3 mid = mix(inA.xyz, inB.xyz, 0.5);
    vec3 side = normalize(cross(dir, normalize(mid)) + vec3(0.0, 1e-5, 0.0));
    float w = inA.w * 3.0; // the quad is wider than the core for the glow falloff
    vec3 p = mix(inA.xyz - dir * w, inB.xyz + dir * w, c.y) + side * (c.x * w);
    vRel = p;
    vUv = vec2(c.x, mix(-w / len, 1.0 + w / len, c.y));
    vColor = vec4(inColor.rgb * inB.w, inColor.a);
    gl_Position = u.viewProj * vec4(p, 1.0);
}
