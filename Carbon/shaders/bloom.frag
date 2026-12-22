#version 450

layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outBloom;

layout(set = 0, binding = 0) uniform sampler2D uSourceTex;

layout(push_constant) uniform BloomPush {
    vec4 params; // xy = invSourceSize, z = threshold (1.25 on pass 0, 0.0 on blur pass), w = passIndex
} pc;

void main() {
    vec2 texel = pc.params.xy;

    if (pc.params.w < 0.5) {
        // Pass 0: 13-tap anti-firefly bright extraction downsample
        vec3 c0 = texture(uSourceTex, inUv).rgb;
        vec3 c1 = texture(uSourceTex, inUv + vec2(-1.0, -1.0) * texel).rgb;
        vec3 c2 = texture(uSourceTex, inUv + vec2( 1.0, -1.0) * texel).rgb;
        vec3 c3 = texture(uSourceTex, inUv + vec2(-1.0,  1.0) * texel).rgb;
        vec3 c4 = texture(uSourceTex, inUv + vec2( 1.0,  1.0) * texel).rgb;
        vec3 avg = (c0 * 4.0 + c1 + c2 + c3 + c4) / 8.0;
        // Clamp extreme single-pixel specular spikes so bloom remains restrained
        avg = min(avg, vec3(14.0));

        float lum = dot(avg, vec3(0.2126, 0.7152, 0.0722));
        float knee = 0.55;
        float thresh = pc.params.z;
        float soft = clamp(lum - thresh + knee, 0.0, 2.0 * knee);
        soft = (soft * soft) / (4.0 * knee + 1e-5);
        float contrib = max(soft, lum - thresh) / max(lum, 1e-4);
        outBloom = vec4(avg * max(contrib, 0.0), 1.0);
    } else {
        // Pass 1: Smooth 9-tap tent blur
        vec3 sum = vec3(0.0);
        sum += texture(uSourceTex, inUv + vec2(-1.5, -1.5) * texel).rgb * 1.0;
        sum += texture(uSourceTex, inUv + vec2( 0.0, -1.5) * texel).rgb * 2.0;
        sum += texture(uSourceTex, inUv + vec2( 1.5, -1.5) * texel).rgb * 1.0;
        sum += texture(uSourceTex, inUv + vec2(-1.5,  0.0) * texel).rgb * 2.0;
        sum += texture(uSourceTex, inUv).rgb                             * 4.0;
        sum += texture(uSourceTex, inUv + vec2( 1.5,  0.0) * texel).rgb * 2.0;
        sum += texture(uSourceTex, inUv + vec2(-1.5,  1.5) * texel).rgb * 1.0;
        sum += texture(uSourceTex, inUv + vec2( 0.0,  1.5) * texel).rgb * 2.0;
        sum += texture(uSourceTex, inUv + vec2( 1.5,  1.5) * texel).rgb * 1.0;
        outBloom = vec4(sum / 16.0, 1.0);
    }
}
