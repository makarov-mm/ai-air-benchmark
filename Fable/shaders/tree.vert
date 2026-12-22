#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - instanced trees with a gentle wind sway.
#include "common.glsl"
layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 3) in vec4 inColor;
layout(location = 5) in vec4 inInstance;  // position, scale
layout(location = 6) in vec4 inInstance2; // sin yaw, cos yaw, tint, type
layout(location = 0) out vec3 vRel;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out vec4 vColor;     // r = baked occlusion, a = material
layout(location = 3) out vec3 vInfo;      // tint, type, height fraction
layout(push_constant) uniform Push { vec4 params; } pc; // x time
void main() {
    float s = inInstance2.x, c = inInstance2.y;
    vec3 p = inPos * inInstance.w;
    vec3 n = inNormal;
    p = vec3(p.x * c + p.z * s, p.y, -p.x * s + p.z * c);
    n = vec3(n.x * c + n.z * s, n.y, -n.x * s + n.z * c);
    // Sway: the crown leans with the wind and rocks slowly; the amount grows with height.
    float hgt = p.y / (10.0 * inInstance.w);
    float phase = inInstance.x * 0.05 + inInstance.z * 0.07;
    vec2 wind = u.windParams.xy / max(u.windParams.z, 0.01);
    float sway = (0.06 + 0.05 * sin(pc.params.x * 1.3 + phase) + 0.025 * sin(pc.params.x * 2.9 + phase * 1.7)) * hgt * hgt * inInstance.w;
    p.xz += wind * sway * 3.0;
    vec3 world = inInstance.xyz + p;
    vRel = world - u.camPos.xyz;
    vNormal = n;
    vColor = inColor;
    vInfo = vec3(inInstance2.z, inInstance2.w, hgt);
    gl_Position = u.viewProj * vec4(vRel, 1.0);
}
