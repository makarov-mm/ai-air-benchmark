#version 450

layout(set = 1, binding = 0) uniform sampler2D uSceneDepth;
layout(location = 0) in vec2 inUV;
layout(location = 0) out float outDepth;

void main() {
    vec2 texel = 1.0 / vec2(textureSize(uSceneDepth, 0));
    float d0 = texture(uSceneDepth, inUV + vec2(-0.25, -0.25) * texel).r;
    float d1 = texture(uSceneDepth, inUV + vec2( 0.25, -0.25) * texel).r;
    float d2 = texture(uSceneDepth, inUV + vec2(-0.25,  0.25) * texel).r;
    float d3 = texture(uSceneDepth, inUV + vec2( 0.25,  0.25) * texel).r;
    // In Reversed-Z, larger depth = closer to camera (conservative foreground depth prevents cloud bleed onto wings!)
    outDepth = max(max(d0, d1), max(d2, d3));
}
