// Screen-space rectangles of the HUD shapes.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "hud_common.glsl"
layout(push_constant, scalar) uniform Push { Shapes shapes; vec2 viewport; uint font; } pc;
layout(location = 0) out vec2 outPixel;
layout(location = 1) flat out uint outIndex;

void main() {
    vec4 b = pc.shapes.v[gl_InstanceIndex].bounds;
    vec2 corner = vec2(gl_VertexIndex == 1 || gl_VertexIndex == 2 || gl_VertexIndex == 4, gl_VertexIndex == 2 || gl_VertexIndex == 4 || gl_VertexIndex == 5);
    outPixel = mix(b.xy, b.zw, corner);
    outIndex = gl_InstanceIndex;
    gl_Position = vec4(outPixel / pc.viewport * 2.0 - 1.0, 0.0, 1.0);
}
