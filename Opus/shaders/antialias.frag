// Edge smoothing for shading aliases that multisampling cannot reach. Works on display-encoded luma.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(push_constant, scalar) uniform Push { uint source; vec2 texel; } pc;
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

vec4 fetch(vec2 offset) { return TEX_LOD(pc.source, LINEAR_CLAMP, inUv + offset * pc.texel, 0.0); }

void main() {
    vec4 m = fetch(vec2(0.0));
    float n = fetch(vec2(0, -1)).a, s = fetch(vec2(0, 1)).a, w = fetch(vec2(-1, 0)).a, e = fetch(vec2(1, 0)).a;
    float low = min(m.a, min(min(n, s), min(w, e))), high = max(m.a, max(max(n, s), max(w, e)));
    float range = high - low;
    if (range < max(0.045, high * 0.14)) {
        outColor = vec4(m.rgb, 1.0);
        return;
    }
    float nw = fetch(vec2(-1, -1)).a, ne = fetch(vec2(1, -1)).a, sw = fetch(vec2(-1, 1)).a, se = fetch(vec2(1, 1)).a;
    float horizontal = abs(nw + ne - 2.0 * n) + 2.0 * abs(w + e - 2.0 * m.a) + abs(sw + se - 2.0 * s);
    float vertical = abs(nw + sw - 2.0 * w) + 2.0 * abs(n + s - 2.0 * m.a) + abs(ne + se - 2.0 * e);
    bool across = horizontal >= vertical;                 // The edge runs along x
    float a = across ? n : w, b = across ? s : e;
    float side = abs(a - m.a) >= abs(b - m.a) ? -1.0 : 1.0;
    float level = 0.5 * (m.a + (side < 0.0 ? a : b)), gradient = max(abs(a - m.a), abs(b - m.a)) * 0.25;
    vec2 normal = across ? vec2(0, side) : vec2(side, 0), along = across ? vec2(1, 0) : vec2(0, 1);

    // Walk along the edge in both directions until its contrast ends.
    float reach[2] = float[](0.0, 0.0), delta[2] = float[](0.0, 0.0);
    for (int d = 0; d < 2; ++d) {
        float direction = d == 0 ? -1.0 : 1.0, distance_ = 1.0;
        for (int i = 0; i < 8; ++i) {
            delta[d] = fetch(normal * 0.5 + along * direction * distance_).a - level;
            if (abs(delta[d]) >= gradient) break;
            distance_ += i < 3 ? 1.0 : 2.0;
        }
        reach[d] = distance_;
    }
    int closer = reach[0] < reach[1] ? 0 : 1;
    bool belongs = (delta[closer] < 0.0) != (m.a - level < 0.0);
    float shift = belongs ? 0.5 - reach[closer] / (reach[0] + reach[1]) : 0.0;
    float average = (2.0 * (n + s + w + e) + nw + ne + sw + se) / 12.0;
    float blob = saturate(abs(average - m.a) / range);
    shift = max(shift, square(blob * blob * (3.0 - 2.0 * blob)) * 0.45);
    outColor = vec4(fetch(normal * shift).rgb, 1.0);
}
