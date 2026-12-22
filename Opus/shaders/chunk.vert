// Small solid fragments: torn metal, casings, splinters and clods expanded from an instance list.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
struct Chunk { vec3 position; float seed; vec3 half_; uint color; vec4 orientation; };
layout(buffer_reference, scalar, buffer_reference_align = 16) readonly buffer Chunks { Chunk v[]; };
layout(push_constant, scalar) uniform Push { FrameData frame; Chunks chunks; } pc;
layout(location = 0) out vec3 outRelative;
layout(location = 1) out vec3 outNormal;
layout(location = 2) flat out uint outColor;

const vec3 NORMALS[6] = vec3[](vec3(0, 0, 1), vec3(0, 0, -1), vec3(1, 0, 0), vec3(-1, 0, 0), vec3(0, 1, 0), vec3(0, -1, 0));

vec3 rotate(vec4 q, vec3 v) {
    vec3 t = 2.0 * cross(q.xyz, v);
    return v + q.w * t + cross(q.xyz, t);
}

void main() {
    Chunk c = pc.chunks.v[gl_InstanceIndex];
    int face = gl_VertexIndex / 6, corner = gl_VertexIndex % 6;
    vec3 n = NORMALS[face], u = abs(n.y) > 0.5 ? vec3(1, 0, 0) : vec3(n.z, 0.0, -n.x), v = cross(n, u);
    vec2 q = vec2(corner == 1 || corner == 2 || corner == 4 ? 1.0 : -1.0, corner == 2 || corner == 4 || corner == 5 ? 1.0 : -1.0);
    vec3 p = n + u * q.x + v * q.y;
    // Skewed corners avoid perfect boxes.
    uint h = hash(uint(c.seed) + uint((p.x > 0.0 ? 1 : 0) + (p.z > 0.0 ? 2 : 0)) * 31u);
    p.xz *= mix(vec2(0.35), vec2(1.0), vec2(unit(h), unit(hash(h))));
    p.y += (unit(hash(h + 5u)) - 0.5) * 1.6;
    outRelative = c.position + rotate(c.orientation, p * c.half_);
    outNormal = rotate(c.orientation, n);
    outColor = c.color;
    gl_Position = pc.frame.viewProjection * vec4(outRelative, 1.0);
}
