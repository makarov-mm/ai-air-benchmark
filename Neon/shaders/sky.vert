#version 450
#include "common.glsl"

layout(location = 0) out vec3 outRayDir;

void main() {
    // Fullscreen triangle at Reversed-Z far plane (z = 0.0)
    vec2 pos[3] = vec2[](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
    vec2 p = pos[gl_VertexIndex];
    gl_Position = vec4(p, 0.0, 1.0);

    vec4 worldFar = g.invViewProj * vec4(p, 0.0, 1.0);
    vec4 worldNear = g.invViewProj * vec4(p, 1.0, 1.0);
    vec3 pFar = worldFar.xyz / worldFar.w;
    vec3 pNear = worldNear.xyz / worldNear.w;
    outRayDir = normalize(pFar - pNear);
}
