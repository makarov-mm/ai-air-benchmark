// Antialiased glyphs, panels, lines, arcs and triangles in display space with straight alpha.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "hud_common.glsl"
layout(push_constant, scalar) uniform Push { Shapes shapes; vec2 viewport; uint font; } pc;
layout(location = 0) in vec2 inPixel;
layout(location = 1) flat in uint inIndex;
layout(location = 0) out vec4 outColor;

vec4 over(vec4 top, vec4 bottom) {
    float a = top.a + bottom.a * (1.0 - top.a);
    return vec4((top.rgb * top.a + bottom.rgb * bottom.a * (1.0 - top.a)) / max(a, 1e-4), a);
}

void main() {
    HudShape s = pc.shapes.v[inIndex];
    vec4 fill = unpackUnorm4x8(s.fill), stroke = unpackUnorm4x8(s.stroke);
    vec4 color = vec4(0.0);
    if (s.type == 0u) {
        vec2 uv = mix(s.a.xy, s.a.zw, (inPixel - s.bounds.xy) / (s.bounds.zw - s.bounds.xy));
        float d = (TEX_LOD(pc.font, LINEAR_CLAMP, uv, 0.0).r - 0.5) * s.width;      // Pixels inside the stroke
        float ink = saturate(d + 0.5), halo = smoothstep(-0.46 * s.width, 0.10 * s.width, d);
        color = over(vec4(fill.rgb, fill.a * ink), vec4(stroke.rgb, stroke.a * halo));
    } else if (s.type == 1u) {
        vec2 d = abs(inPixel - s.a.xy) - s.a.zw + s.b.x;
        float distance_ = length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - s.b.x;
        float inside = saturate(0.5 - distance_), edge = saturate(0.5 - (abs(distance_ + s.width * 0.5) - s.width * 0.5));
        // Panels are slightly lighter toward the top.
        vec3 tone = fill.rgb * (1.0 + 0.35 * (1.0 - (inPixel.y - s.bounds.y) / (s.bounds.w - s.bounds.y)));
        color = over(vec4(stroke.rgb, stroke.a * edge), vec4(tone, fill.a * inside));
    } else if (s.type == 2u) {
        vec2 p = inPixel - s.a.xy, d = s.a.zw - s.a.xy;
        float distance_ = length(p - d * saturate(dot(p, d) / max(dot(d, d), 1e-6))) - s.width * 0.5;
        color = over(vec4(fill.rgb, fill.a * saturate(0.5 - distance_)), vec4(0.0, 0.0, 0.0, 0.42 * fill.a * smoothstep(2.6, 0.0, distance_)));
    } else if (s.type == 3u) {
        vec2 p = inPixel - s.a.xy;
        float r = length(p), distance_ = abs(r - s.a.z) - s.width * 0.5;
        float angle = atan(p.x, -p.y), delta = abs(mod(angle - s.b.x + PI, 2.0 * PI) - PI);
        distance_ = max(distance_, (delta - s.b.y) * r);
        color = over(vec4(fill.rgb, fill.a * saturate(0.5 - distance_)), vec4(0.0, 0.0, 0.0, 0.36 * fill.a * smoothstep(2.4, 0.0, distance_)));
    } else {
        vec2 a = s.a.xy, b = s.a.zw, c = s.b.xy;
        vec2 ab = normalize(b - a), bc = normalize(c - b), ca = normalize(a - c);
        float distance_ = max(dot(inPixel - a, vec2(ab.y, -ab.x)), max(dot(inPixel - b, vec2(bc.y, -bc.x)), dot(inPixel - c, vec2(ca.y, -ca.x))));
        color = vec4(fill.rgb, fill.a * saturate(0.5 - distance_));
    }
    if (color.a <= 0.002) discard;
    outColor = color;
}
