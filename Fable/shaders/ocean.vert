#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - ocean surface: a polar grid centered under the camera that reaches the horizon.
#include "common.glsl"
layout(location = 0) in vec2 inPolar; // x = ring fraction 0..1, y = angle fraction 0..1
layout(location = 0) out vec3 vRel;
void main() {
    float t = inPolar.x;
    // Rings grow exponentially from 2 m to about 90 km.
    float r = 2.0 * (exp(t * 10.72) - 1.0);
    float a = inPolar.y * 6.28318530718;
    vec3 world = vec3(u.camPos.x + cos(a) * r, 0.0, u.camPos.z + sin(a) * r);
    vRel = world - u.camPos.xyz;
    gl_Position = u.viewProj * vec4(vRel, 1.0);
}
