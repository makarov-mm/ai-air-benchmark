// Depth of an aircraft in one shadow cascade.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "aircraft_common.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; Vertices vertices; Aircraft aircraft; uint cascade; } pc;

void main() {
    ModelVertex v = pc.vertices.v[gl_VertexIndex];
    PartMatrix m = pc.aircraft.parts[v.data & 255u];
    vec3 relative = m.x * v.position.x + m.y * v.position.y + m.z * v.position.z + m.offset;
    gl_Position = pc.frame.shadowMatrix[pc.cascade] * vec4(relative, 1.0);
    if (((v.data >> 8) & 255u) == BLADE && pc.aircraft.bladeFade < 0.5) gl_Position = vec4(0.0);
}
