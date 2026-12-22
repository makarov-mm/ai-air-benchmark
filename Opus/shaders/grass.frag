#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "lighting.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; } pc;
layout(location = 0) in vec3 inRelative;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec3 inColor;
layout(location = 0) out vec4 outColor;

void main() {
    FrameData f = pc.frame;
    Surface s;
    s.albedo = inColor;
    s.metallic = 0.0;
    s.normal = normalize(inNormal);
    s.geometricNormal = s.normal;
    s.roughness = 0.75;
    s.occlusion = 0.85;
    s.emission = vec3(0.0);
    s.translucency = 0.4;
    outColor = vec4(applyHaze(f, shadeSurface(f, s, inRelative, 1.0), inRelative), 1.0);
}
