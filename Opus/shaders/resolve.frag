// Multisample resolve weighted by brightness, which keeps edges against bright clouds smooth.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(push_constant, scalar) uniform Push { uint source; int samples; } pc;
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec3 sum = vec3(0.0);
    float weight = 0.0;
    for (int i = 0; i < pc.samples; ++i) {
        vec3 c = min(fetchSample(pc.source, p, i, pc.samples).rgb, vec3(4000.0));
        float w = 1.0 / (1.0 + luminance(c));
        sum += c * w;
        weight += w;
    }
    outColor = vec4(sum / weight, 1.0);
}
