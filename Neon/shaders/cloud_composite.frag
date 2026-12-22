#version 450
#include "common.glsl"

layout(set = 1, binding = 0) uniform sampler2D uCloudTex;
layout(set = 1, binding = 1) uniform sampler2D uSceneDepth;
layout(set = 1, binding = 2) uniform sampler2D uHalfDepth;

layout(location = 0) in vec2 inUV;
layout(location = 0) out vec4 outColor; // Premultiplied composite: Src=ONE, Dst=SRC_ALPHA (out.rgb + dst * out.a)

void main() {
    float fullD = texture(uSceneDepth, inUV).r;
    vec2 halfTexel = 1.0 / vec2(textureSize(uCloudTex, 0));

    // Depth-aware 4-tap bilateral upsample prevents halos around aircraft wings against bright clouds!
    vec2 offs[4] = vec2[](
        vec2(-0.5, -0.5), vec2(0.5, -0.5),
        vec2(-0.5,  0.5), vec2(0.5,  0.5)
    );
    vec4 accum = vec4(0.0);
    float wSum = 0.0;
    for (int i = 0; i < 4; ++i) {
        vec2 suv = clamp(inUV + offs[i] * halfTexel, vec2(0.001), vec2(0.999));
        float hd = texture(uHalfDepth, suv).r;
        float w = 1.0 / (0.00025 + abs(fullD - hd) * 32.0);
        accum += texture(uCloudTex, suv) * w;
        wSum += w;
    }
    vec4 cloud = accum / max(wSum, 1e-5);

    // Pipeline blend state: srcColor=ONE, dstColor=SRC_ALPHA
    // Output rgb = in-scattered cloud radiance, a = transmittance T!
    outColor = vec4(cloud.rgb, clamp(cloud.a, 0.0, 1.0));
}
