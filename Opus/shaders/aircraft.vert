// Places every part of an aircraft with its own matrix.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "aircraft_common.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; Vertices vertices; Aircraft aircraft; } pc;
layout(location = 0) out vec3 outRelative;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec2 outUv;
layout(location = 3) out vec3 outBody;
layout(location = 4) flat out uint outData;
layout(location = 5) out vec3 outBodyNormal;

void main() {
    ModelVertex v = pc.vertices.v[gl_VertexIndex];
    PartMatrix m = pc.aircraft.parts[v.data & 255u];
    vec3 n = unpackNormal(v.normal);
    outRelative = m.x * v.position.x + m.y * v.position.y + m.z * v.position.z + m.offset;
    outNormal = m.x * n.x + m.y * n.y + m.z * n.z;
    outUv = v.uv;
    outBody = v.position;
    outBodyNormal = n;
    outData = v.data;
    gl_Position = pc.frame.viewProjection * vec4(outRelative, 1.0);
    // Blurred blades are replaced by the translucent disk.
    if (((v.data >> 8) & 255u) == BLADE && pc.aircraft.bladeFade <= 0.0) gl_Position = vec4(0.0);
}
