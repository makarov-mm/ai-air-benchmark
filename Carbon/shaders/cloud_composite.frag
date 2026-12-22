#version 450

layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outCloudBlend; // Blended onto HDR target with src=ONE, dst=SRC_ALPHA

layout(set = 1, binding = 0) uniform sampler2D uOpaqueDepthTex;
layout(set = 1, binding = 1) uniform sampler2D uCloudHalfTex;

void main() {
    float centerDepth = texture(uOpaqueDepthTex, inUv).r;
    vec2 halfTexel = 1.0 / vec2(textureSize(uCloudHalfTex, 0));

    // Depth-aware 4-tap bilateral upsample so aircraft wing & propeller silhouettes stay razor sharp!
    const vec2 offsets[4] = vec2[4](
        vec2(-0.5, -0.5),
        vec2( 0.5, -0.5),
        vec2(-0.5,  0.5),
        vec2( 0.5,  0.5)
    );

    vec4 sumCloud = vec4(0.0);
    float sumW = 0.0;
    for (int i = 0; i < 4; ++i) {
        vec2 sampleUv = clamp(inUv + offsets[i] * halfTexel, vec2(0.001), vec2(0.999));
        float sampleDepth = texture(uOpaqueDepthTex, sampleUv).r;
        float depthDiff = abs(centerDepth - sampleDepth);
        float w = exp(-depthDiff * 1200.0) + 1e-4;
        sumCloud += texture(uCloudHalfTex, sampleUv) * w;
        sumW += w;
    }

    outCloudBlend = sumCloud / max(sumW, 1e-5);
}
