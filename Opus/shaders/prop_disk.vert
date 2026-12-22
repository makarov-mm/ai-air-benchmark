// Translucent disk that replaces fast propeller blades.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; vec3 center; float radius; vec3 right; float opacity; vec3 up; float phase; vec3 tip; float speed; } pc;
layout(location = 0) out vec3 outRelative;
layout(location = 1) out vec2 outDisk;

void main() {
    // Triangle fan around the hub
    int corner = gl_VertexIndex % 3, slice = gl_VertexIndex / 3;
    float angle = (float(slice) + (corner == 2 ? 1.0 : 0.0)) / 48.0 * 2.0 * PI;
    outDisk = corner == 0 ? vec2(0.0) : vec2(cos(angle), sin(angle)) * 1.003;
    outRelative = pc.center + (pc.right * outDisk.x + pc.up * outDisk.y) * pc.radius;
    gl_Position = pc.frame.viewProjection * vec4(outRelative, 1.0);
}
