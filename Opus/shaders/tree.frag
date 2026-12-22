// Leaves with light shining through, and bark.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "tree_common.glsl"
#include "lighting.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; SceneryVertices vertices; Trees trees; uint cascade; } pc;
layout(location = 0) in vec3 inRelative;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec3 inTint;
layout(location = 4) flat in uint inLayer;
layout(location = 0) out vec4 outColor;

void main() {
    FrameData f = pc.frame;
    vec4 color = ARR(f.textures.foliage, ANISO_REPEAT, vec3(inUv, inLayer));
    float alpha = 1.0;
    if (inLayer != 3u) {
        // Mip maps thin out the coverage. Restore it and sharpen the edge to about one pixel.
        vec2 size = vec2(textureSize(gArrays[f.textures.foliage], 0).xy);
        vec2 dx = dFdx(inUv) * size, dy = dFdy(inUv) * size;
        float mip = max(0.5 * log2(max(dot(dx, dx), dot(dy, dy))), 0.0);
        alpha = color.a * (1.0 + mip * 0.28);
        alpha = saturate((alpha - 0.42) / max(fwidth(alpha), 0.001) + 0.5);
        if (alpha <= 0.02) discard;
    }
    Surface s;
    s.albedo = color.rgb * inTint;
    s.metallic = 0.0;
    s.normal = normalize(inNormal);
    s.geometricNormal = s.normal;
    s.roughness = inLayer == 3u ? 0.92 : 0.70;
    s.occlusion = 1.0;
    s.emission = vec3(0.0);
    s.translucency = inLayer == 3u ? 0.0 : 0.75;
    vec3 lit = shadeSurface(f, s, inRelative, 1.0);
    outColor = vec4(applyHaze(f, lit, inRelative), alpha);
}
