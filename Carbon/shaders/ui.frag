#version 450

layout(location = 0) in vec2 inUv;
layout(location = 1) in vec4 inColor;

layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform sampler2D uFontTex;

void main() {
    // Negative UV.x flags solid untextured UI panel/vector geometry!
    if (inUv.x < -0.5) {
        outColor = inColor;
    } else {
        float cov = texture(uFontTex, inUv).a;
        outColor = vec4(inColor.rgb, inColor.a * cov);
    }
}
