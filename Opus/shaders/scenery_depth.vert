// Depth of buildings in one shadow cascade.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "scenery_common.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; SceneryVertices vertices; uint cascade; } pc;

void main() {
    SceneryVertex v = pc.vertices.v[gl_VertexIndex];
    vec3 relative = sceneryMotion(v.position, v.uv, (v.material >> 5) & 7u, pc.frame.time) - pc.frame.camera;
    gl_Position = pc.frame.shadowMatrix[pc.cascade] * vec4(relative, 1.0);
}
