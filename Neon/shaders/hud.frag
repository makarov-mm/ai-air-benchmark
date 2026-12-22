#version 450

layout(set = 0, binding = 0) uniform sampler2D uFontAtlas;

layout(push_constant) uniform HudPC {
    vec2 invScreenSize;
    float useFontTex;
    float pad;
} pc;

layout(location = 0) in vec2 inUV;
layout(location = 1) in vec4 inColor;

layout(location = 0) out vec4 outColor;

void main() {
    if (pc.useFontTex > 0.5) {
        float a = texture(uFontAtlas, inUV).a;
        if (a < 0.02) discard;
        outColor = vec4(inColor.rgb, inColor.a * a);
    } else {
        outColor = inColor;
    }
}
