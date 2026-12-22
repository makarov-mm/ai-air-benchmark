#version 450

layout(set = 1, binding = 0) uniform sampler2D uInputTex;
layout(push_constant) uniform BlurPC {
    vec4 dirAndRadius; // xy = blur direction in texels
} pc;

layout(location = 0) in vec2 inUV;
layout(location = 0) out vec4 outColor;

void main() {
    vec2 texel = pc.dirAndRadius.xy / vec2(textureSize(uInputTex, 0));
    const float w[5] = float[](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);
    vec3 sum = texture(uInputTex, inUV).rgb * w[0];
    for (int i = 1; i < 5; ++i) {
        vec2 off = texel * float(i) * 1.45;
        sum += texture(uInputTex, inUV + off).rgb * w[i];
        sum += texture(uInputTex, inUV - off).rgb * w[i];
    }
    outColor = vec4(sum, 1.0);
}
