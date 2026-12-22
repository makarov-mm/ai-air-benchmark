#version 450
// BREAKWATER - final composite: bloom, exposure, tone mapping to the sRGB swapchain.
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;
layout(set = 0, binding = 0) uniform sampler2D uScene;
layout(set = 0, binding = 1) uniform sampler2D uBloom;
layout(set = 0, binding = 2) uniform sampler2D uLuminance;
layout(push_constant) uniform Push { vec4 params; } pc; // x bloom strength, y exposure key, z vignette, w bloom levels

// Filmic curve with a linear toe-to-mid section and a smooth shoulder (applied per channel on a
// luminance-preserving mix to keep bright clouds from clipping to white).
vec3 filmic(vec3 x) {
    const float a = 2.35, b = 0.06, c = 2.25, d = 0.62, e = 0.16;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

float hashNoise(vec2 p) {
    uvec2 q = uvec2(ivec2(p));
    uint h = q.x * 0x6A09E667u ^ (q.y * 0xBB67AE85u + 0x3C6EF373u);
    h ^= h >> 15; h *= 0xA54FF53Bu; h ^= h >> 13;
    return float(h >> 8) * (1.0 / 16777216.0);
}

void main() {
    vec3 hdr = texture(uScene, vUv).rgb;
    vec3 bloom = texture(uBloom, vUv).rgb;
    float adapted = max(texture(uLuminance, vec2(0.5)).r, 1e-4);
    float exposure = clamp(pc.params.y / adapted, 0.30, 6.0);
    // The bloom chain is the sum of all blur levels: normalize, then blend a small share over the image.
    vec3 c = mix(hdr, bloom / max(pc.params.w, 1.0), pc.params.x) * exposure;
    float lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
    vec3 perChannel = filmic(c);
    vec3 byLum = c * (filmic(vec3(lum)).x / max(lum, 1e-5));
    vec3 mapped = mix(perChannel, clamp(byLum, 0.0, 1.0), 0.35);
    // Very light vignette.
    vec2 q = vUv - 0.5;
    mapped *= 1.0 - pc.params.z * dot(q, q);
    // Dither to hide banding in smooth sky gradients (applied in display space by the sRGB target).
    mapped += (hashNoise(gl_FragCoord.xy) - 0.5) * (1.0 / 420.0);
    outColor = vec4(max(mapped, 0.0), 1.0);
}
