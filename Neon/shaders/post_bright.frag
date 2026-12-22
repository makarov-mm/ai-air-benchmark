#version 450
#include "common.glsl"

layout(set = 1, binding = 0) uniform sampler2D uHdrColor;
layout(location = 0) in vec2 inUV;
layout(location = 0) out vec4 outColor;

void main() {
    // 4-tap Karis-weighted downsample + soft bloom threshold (preserves bright cloud detail while glowing sun/fire/tracers!)
    vec2 texel = 1.0 / vec2(textureSize(uHdrColor, 0));
    vec3 c0 = texture(uHdrColor, inUV + vec2(-0.5, -0.5) * texel).rgb;
    vec3 c1 = texture(uHdrColor, inUV + vec2( 0.5, -0.5) * texel).rgb;
    vec3 c2 = texture(uHdrColor, inUV + vec2(-0.5,  0.5) * texel).rgb;
    vec3 c3 = texture(uHdrColor, inUV + vec2( 0.5,  0.5) * texel).rgb;

    float w0 = 1.0 / (1.0 + dot(c0, vec3(0.2126, 0.7152, 0.0722)));
    float w1 = 1.0 / (1.0 + dot(c1, vec3(0.2126, 0.7152, 0.0722)));
    float w2 = 1.0 / (1.0 + dot(c2, vec3(0.2126, 0.7152, 0.0722)));
    float w3 = 1.0 / (1.0 + dot(c3, vec3(0.2126, 0.7152, 0.0722)));
    vec3 avg = (c0 * w0 + c1 * w1 + c2 * w2 + c3 * w3) / (w0 + w1 + w2 + w3);

    float lum = max(avg.r, max(avg.g, avg.b));
    float threshold = 1.65;
    float knee = 0.65;
    float soft = clamp(lum - threshold + knee, 0.0, 2.0 * knee);
    soft = (soft * soft) / (4.0 * knee + 1e-5);
    float contrib = max(soft, lum - threshold) / max(lum, 1e-4);

    // Clamp extreme specular spikes so bloom always stays restrained & clean
    vec3 bloom = min(avg * contrib, vec3(6.0));
    outColor = vec4(bloom, 1.0);
}
