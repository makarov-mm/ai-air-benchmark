#version 450
// BREAKWATER - bloom downsample: four bilinear taps; the first level damps single very bright pixels.
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;
layout(set = 0, binding = 0) uniform sampler2D uSrc;
layout(push_constant) uniform Push { vec4 params; } pc; // xy source texel size, z first level
void main() {
    vec2 t = pc.params.xy;
    vec3 a = texture(uSrc, vUv + vec2(-t.x, -t.y)).rgb;
    vec3 b = texture(uSrc, vUv + vec2(t.x, -t.y)).rgb;
    vec3 c = texture(uSrc, vUv + vec2(-t.x, t.y)).rgb;
    vec3 d = texture(uSrc, vUv + vec2(t.x, t.y)).rgb;
    if (pc.params.z > 0.5) {
        const vec3 lw = vec3(0.2126, 0.7152, 0.0722);
        float wa = 1.0 / (1.0 + dot(a, lw)), wb = 1.0 / (1.0 + dot(b, lw)), wc = 1.0 / (1.0 + dot(c, lw)), wd = 1.0 / (1.0 + dot(d, lw));
        vec3 avg = (a * wa + b * wb + c * wc + d * wd) / (wa + wb + wc + wd);
        outColor = vec4(min(avg, vec3(64.0)), 1.0);
    } else {
        outColor = vec4((a + b + c + d) * 0.25, 1.0);
    }
}
