// Renders one tree orthographically from a fixed direction for the distant versions.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "tree_common.glsl"
layout(push_constant, scalar) uniform Push { SceneryVertices vertices; vec3 right; vec3 up; vec3 toward; uint foliage; } pc;
layout(location = 0) out vec3 outNormal;
layout(location = 1) out vec2 outUv;
layout(location = 2) out vec3 outTint;
layout(location = 3) flat out uint outLayer;

void main() {
    SceneryVertex v = pc.vertices.v[gl_VertexIndex];
    vec3 p = v.position - vec3(0.0, 0.5, 0.0);
    outNormal = octahedralNormal(v.normal);
    outUv = v.uv;
    outTint = vertexTint(v.material);
    outLayer = v.material & 31u;
    gl_Position = vec4(dot(p, pc.right) / IMPOSTOR_HALF, -dot(p, pc.up) / IMPOSTOR_HALF, 0.5 + 0.4 * dot(p, pc.toward), 1.0);
}
