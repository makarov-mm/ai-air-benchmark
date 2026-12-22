// Nearest depth of all samples as a plain texture for soft particles, clouds and flares.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(push_constant, scalar) uniform Push { uint source; int samples; } pc;
layout(location = 0) in vec2 inUv;
layout(location = 0) out float outDepth;

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    float depth = 0.0;
    for (int i = 0; i < pc.samples; ++i) depth = max(depth, fetchSample(pc.source, p, i, pc.samples).r);
    outDepth = depth;
}
