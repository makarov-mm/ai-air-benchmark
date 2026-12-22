#version 450
// BREAKWATER - temporal accumulation of the cloud layer: the previous result is reprojected with the
// distance of the cloud front and blended with the new, jittered density samples.
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec2 outDepth;
layout(set = 0, binding = 0, std140) uniform FrameUbo {
    mat4 viewProj;
    mat4 invViewProj;
    mat4 prevViewProj;
    mat4 shadowMat[4];
    vec4 camPos;
    vec4 prevCamPos;
} u;
layout(set = 0, binding = 1) uniform sampler2D uRaw;
layout(set = 0, binding = 2) uniform sampler2D uRawDepth;
layout(set = 0, binding = 3) uniform sampler2D uPrev;
layout(set = 0, binding = 4) uniform sampler2D uPrevDepth;
layout(push_constant) uniform Push { vec4 params; } pc; // x blend toward the new sample, yz texel size

void main() {
    vec4 cur = texture(uRaw, vUv);
    vec2 texel = pc.params.yz;
    // Front and back distance: nearest cloud in a small neighborhood, so that cloud edges keep a distance.
    vec2 depth = texture(uRawDepth, vUv).rg;
    vec4 lo = cur, hi = cur;
    const vec2 offs[4] = vec2[4](vec2(1.0, 0.0), vec2(-1.0, 0.0), vec2(0.0, 1.0), vec2(0.0, -1.0));
    for (int i = 0; i < 4; ++i) {
        vec2 uv = vUv + offs[i] * texel;
        vec2 d = texture(uRawDepth, uv).rg;
        if (d.x < depth.x) depth = d;
        vec4 c = texture(uRaw, uv);
        lo = min(lo, c);
        hi = max(hi, c);
    }
    float blend = pc.params.x;
    vec4 result = cur;
    vec2 resultDepth = depth;
    if (blend < 0.999) {
        vec4 rel4 = u.invViewProj * vec4(vUv * 2.0 - 1.0, 0.0001, 1.0);
        vec3 dir = normalize(rel4.xyz / rel4.w);
        float dist = depth.x < 9.0e5 ? depth.x : 16000.0;
        vec3 world = u.camPos.xyz + dir * dist;
        vec4 clip = u.prevViewProj * vec4(world - u.prevCamPos.xyz, 1.0);
        vec2 uvPrev = clip.xy / max(clip.w, 1e-4) * 0.5 + 0.5;
        if (clip.w > 0.0 && uvPrev.x > 0.0 && uvPrev.x < 1.0 && uvPrev.y > 0.0 && uvPrev.y < 1.0) {
            vec4 hist = texture(uPrev, uvPrev);
            vec2 histDepth = texture(uPrevDepth, uvPrev).rg;
            // Limit the history to the range of the new neighborhood (widened: the new samples are noisy).
            vec4 range = (hi - lo) * 0.75 + vec4(0.04);
            hist = clamp(hist, lo - range, hi + range);
            result = mix(hist, cur, blend);
            if (depth.x < 9.0e5 && histDepth.x < 9.0e5) resultDepth = mix(histDepth, depth, 0.35);
        }
    }
    outColor = result;
    outDepth = resultDepth;
}
