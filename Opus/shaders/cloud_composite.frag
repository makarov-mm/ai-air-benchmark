// Blends the cloud layer over the scene for every sample with edge-aware upsampling.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; uint clouds; uint guide; uint depth; int samples; } pc;
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

void main() {
    FrameData f = pc.frame;
    float raw = fetchSample(pc.depth, ivec2(gl_FragCoord.xy), gl_SampleID, pc.samples).r;
    vec3 direction = viewRay(f, inUv);
    float own = raw > 0.0 ? min(linearDepth(f, raw) / max(dot(direction, f.cameraForward), 1e-3), 60000.0) : 60000.0;
    vec2 size = vec2(textureSize(gTextures[pc.clouds], 0));
    vec2 p = inUv * size - 0.5, base = floor(p), t = p - base;
    vec4 sum = vec4(0.0);
    float total = 0.0;
    for (int i = 0; i < 4; ++i) {
        ivec2 o = ivec2(i & 1, i >> 1);
        ivec2 q = clamp(ivec2(base) + o, ivec2(0), ivec2(size) - 1);
        float g = texelFetch(gTextures[pc.guide], q, 0).x;
        float bilinear = (o.x == 0 ? 1.0 - t.x : t.x) * (o.y == 0 ? 1.0 - t.y : t.y);
        float difference = abs(g - own) / max(min(g, own), 1.0);
        float w = (bilinear + 1e-3) / (1e-3 + difference * difference * 20.0);
        sum += texelFetch(gTextures[pc.clouds], q, 0) * w;
        total += w;
    }
    vec4 c = sum / total;
    outColor = vec4(c.rgb, 1.0 - c.a);
}
