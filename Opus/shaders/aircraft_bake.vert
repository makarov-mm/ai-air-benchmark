// Unfolds an aircraft mesh into texture space for painting.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "aircraft_common.glsl"
layout(push_constant, scalar) uniform Push { Vertices vertices; uint type; float size; } pc;
layout(location = 0) out vec3 outPosition;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec2 outPanel;
layout(location = 3) flat out uint outData;

void main() {
    ModelVertex v = pc.vertices.v[gl_VertexIndex];
    outPosition = v.position;
    outNormal = unpackNormal(v.normal);
    outPanel = v.panel;
    outData = v.data;
    gl_Position = vec4(v.uv * 2.0 - 1.0, 0.5, 1.0);
}
