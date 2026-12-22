#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "tree_common.glsl"
#include "lighting.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; Trees trees; float near; uint cascade; uint albedo; uint normal; } pc;
layout(location = 0) in vec3 inRelative;
layout(location = 1) in vec2 inUv;
layout(location = 2) flat in vec2 inFrame;
layout(location = 3) flat in uint inKind;
layout(location = 4) flat in float inRotation;
layout(location = 0) out vec4 outColor;

void main() {
    FrameData f = pc.frame;
    vec2 cells = vec2(IMPOSTOR_VIEWS, IMPOSTOR_TILTS), uv = (inFrame + clamp(inUv, 0.008, 0.992)) / cells;
    // Explicit gradients keep the filtering continuous across the picture borders.
    vec2 dx = dFdx(inUv) / cells, dy = dFdy(inUv) / cells;
    float species = float(inKind & 255u);
    vec4 color = textureGrad(sampler2DArray(gArrays[pc.albedo], gSamplers[LINEAR_CLAMP]), vec3(uv, species), dx, dy);
    vec2 size = vec2(textureSize(gArrays[pc.albedo], 0).xy);
    float mip = max(0.5 * log2(max(dot(dx * size, dx * size), dot(dy * size, dy * size))), 0.0);
    float alpha = color.a * (1.0 + mip * 0.24);
    alpha = saturate((alpha - 0.42) / max(fwidth(alpha), 0.001) + 0.5);
    if (alpha <= 0.02) discard;
    vec4 n = textureGrad(sampler2DArray(gArrays[pc.normal], gSamplers[LINEAR_CLAMP]), vec3(uv, species), dx, dy) / max(color.a, 0.05);
    Surface s;
    s.albedo = color.rgb / max(color.a, 0.05) * mix(vec3(1.0), treeTint(inKind), n.a);
    s.metallic = 0.0;
    s.normal = normalize(rotateY(n.xyz * 2.0 - 1.0, inRotation) + vec3(0.0, 0.08, 0.0));
    s.geometricNormal = s.normal;
    s.roughness = 0.78;
    // The lower parts of a crown receive less light from the sky.
    s.occlusion = mix(0.45, 1.0, smoothstep(0.95, 0.35, inUv.y));
    s.emission = vec3(0.0);
    s.translucency = 0.6;
    vec3 lit = shadeSurface(f, s, inRelative, 1.0);
    outColor = vec4(applyHaze(f, lit, inRelative), alpha);
}
