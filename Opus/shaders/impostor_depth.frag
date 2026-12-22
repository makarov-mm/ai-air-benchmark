#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "tree_common.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; Trees trees; float near; uint cascade; uint albedo; uint normal; } pc;
layout(location = 1) in vec2 inUv;
layout(location = 2) flat in vec2 inFrame;
layout(location = 3) flat in uint inKind;

void main() {
    vec2 uv = (inFrame + clamp(inUv, 0.008, 0.992)) / vec2(IMPOSTOR_VIEWS, IMPOSTOR_TILTS);
    if (ARR_LOD(pc.albedo, LINEAR_CLAMP, vec3(uv, float(inKind & 255u)), 1.0).a < 0.35) discard;
}
