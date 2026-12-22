// Buildings, vehicles, harbor structures and vessels.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "scenery_common.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; SceneryVertices vertices; } pc;
layout(location = 0) out vec3 outRelative;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec2 outUv;
layout(location = 3) out vec3 outTint;
layout(location = 4) flat out uint outLayer;

void main() {
    SceneryVertex v = pc.vertices.v[gl_VertexIndex];
    outRelative = sceneryMotion(v.position, v.uv, (v.material >> 5) & 7u, pc.frame.time) - pc.frame.camera;
    outNormal = octahedralNormal(v.normal);
    outUv = v.uv;
    outTint = vertexTint(v.material);
    outLayer = v.material & 31u;
    gl_Position = pc.frame.viewProjection * vec4(outRelative, 1.0);
}
