// Leaf coverage in the shadow maps.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; } pc;
layout(location = 2) in vec2 inUv;
layout(location = 4) flat in uint inLayer;

void main() {
    if (inLayer != 3u && ARR(pc.frame.textures.foliage, LINEAR_REPEAT, vec3(inUv, inLayer)).a < 0.35) discard;
}
