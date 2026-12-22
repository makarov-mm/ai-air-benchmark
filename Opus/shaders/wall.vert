// Stone walls, hedges and wire fences expanded from their end points.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
struct WallInstance { vec3 a; vec3 b; uint kind; };
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer Walls { WallInstance v[]; };
layout(push_constant, scalar) uniform Push { FrameData frame; Walls walls; } pc;
layout(location = 0) out vec3 outRelative;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec2 outUv;
layout(location = 3) out vec3 outTint;
layout(location = 4) flat out uint outLayer;

const vec3 NORMALS[6] = vec3[](vec3(0, 0, 1), vec3(0, 0, -1), vec3(1, 0, 0), vec3(-1, 0, 0), vec3(0, 1, 0), vec3(0, -1, 0));

void main() {
    WallInstance w = pc.walls.v[gl_InstanceIndex];
    uint kind = w.kind & 255u, seed = w.kind >> 8;
    int box = gl_VertexIndex / 36, face = (gl_VertexIndex % 36) / 6, corner = gl_VertexIndex % 6;
    vec3 n = NORMALS[face];
    vec3 u = abs(n.y) > 0.5 ? vec3(1, 0, 0) : vec3(n.z, 0.0, -n.x), v = cross(n, u);
    vec2 q = vec2(corner == 1 || corner == 2 || corner == 4 ? 1.0 : -1.0, corner == 2 || corner == 4 || corner == 5 ? 1.0 : -1.0);
    vec3 p = n + u * q.x + v * q.y;                 // Corner of the unit cube, x runs along the segment

    vec3 along = w.b - w.a, axis = normalize(vec3(along.x, 0.0, along.z)), side = vec3(-axis.z, 0.0, axis.x);
    float t0 = 0.0, t1 = 1.0, low = -0.5, high = 1.1, half_ = 0.27;
    outLayer = 8u;
    outTint = vec3(1.05, 1.0, 0.92) * mix(0.85, 1.12, unit(hash(seed)));
    bool hidden = false;
    if (kind == 0u) {
        high = mix(0.95, 1.25, unit(hash(seed + 1u)));
        if (box == 1) {
            low = high;
            high += 0.16;
            half_ = 0.20;
            t0 = 0.06;
            t1 = 0.93;
            outTint *= 1.15;
        }
        hidden = box > 1;
    } else if (kind == 1u) {
        outLayer = 10u;
        outTint = vec3(0.42, 0.33, 0.22);
        if (box < 2) {
            t0 = box == 0 ? 0.0 : 0.5;
            t1 = t0 + 0.012;
            half_ = 0.05;
            high = 1.55;
        } else {
            low = 0.45 + 0.45 * float(box - 2);
            high = low + 0.022;
            half_ = 0.011;
            outTint = vec3(0.30, 0.30, 0.29);
        }
    } else {
        // Hedges are wider at the bottom and slightly uneven.
        outLayer = 13u;
        high = mix(1.5, 2.1, unit(hash(seed + 2u)));
        half_ = p.y > 0.0 ? 0.55 : 0.85;
        outTint = vec3(0.16, 0.23, 0.08) * mix(0.8, 1.2, unit(hash(seed + 3u)));
        hidden = box > 0;
    }
    float t = p.x > 0.0 ? t1 : t0;
    vec3 base = w.a + along * t;
    vec3 position = base + side * (p.z * half_) + vec3(0.0, p.y > 0.0 ? high : low, 0.0);
    outRelative = position - pc.frame.camera;
    outNormal = normalize(axis * n.x + vec3(0, n.y, 0) + side * n.z);
    float length_ = length(along);
    outUv = vec2(abs(n.x) > 0.5 ? p.z * half_ : t * length_, abs(n.y) > 0.5 ? p.z * half_ : (p.y > 0.0 ? high : low)) / 4.5 + vec2(unit(hash(seed + 7u)), 0.0);
    gl_Position = hidden ? vec4(0.0) : pc.frame.viewProjection * vec4(outRelative, 1.0);
}
