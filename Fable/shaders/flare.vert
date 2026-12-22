#version 450
// BREAKWATER - lens flare sprites. Visibility of the sun is measured against the scene depth and the cloud layer.
layout(location = 0) out vec2 vUv;
layout(location = 1) out vec4 vColor; // rgb color, a kind
layout(set = 0, binding = 0) uniform sampler2D uDepth;
layout(set = 0, binding = 1) uniform sampler2D uCloud;
layout(set = 0, binding = 2) uniform sampler2D uLuminance;
layout(push_constant) uniform Push { vec4 pos; vec4 size; vec4 color; } pc; // pos: sun xy, sprite xy; size: xy, strength, kind
void main() {
    const vec2 corners[6] = vec2[6](vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, 1.0));
    vec2 c = corners[gl_VertexIndex];
    vec2 sunUv = pc.pos.xy * 0.5 + 0.5;
    float vis = 0.0;
    const int TAPS = 12;
    for (int i = 0; i < TAPS; ++i) {
        float a = float(i) * 2.39996, r = sqrt((float(i) + 0.5) / float(TAPS)) * 0.012;
        vec2 uv = sunUv + vec2(cos(a) / pc.color.w, sin(a)) * r;
        if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) continue;
        float depth = textureLod(uDepth, uv, 0.0).r;
        float cloudT = textureLod(uCloud, uv, 0.0).a;
        vis += (depth < 1e-6 ? 1.0 : 0.0) * cloudT * cloudT;
    }
    vis /= float(TAPS);
    // The flare is weaker when the eye is adapted to a bright scene.
    float lum = max(textureLod(uLuminance, vec2(0.5), 0.0).r, 1e-3);
    float adapt = clamp(0.45 / lum, 0.6, 1.5);
    vUv = c;
    vColor = vec4(pc.color.rgb * (pc.size.z * vis * adapt), pc.size.w);
    gl_Position = vec4(pc.pos.zw + c * pc.size.xy, 0.0, 1.0);
}
