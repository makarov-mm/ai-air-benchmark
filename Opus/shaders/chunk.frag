#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "lighting.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; } pc;
layout(location = 0) in vec3 inRelative;
layout(location = 1) in vec3 inNormal;
layout(location = 2) flat in uint inColor;
layout(location = 0) out vec4 outColor;

void main() {
    FrameData f = pc.frame;
    vec4 c = unpackUnorm4x8(inColor);
    Surface s;
    s.albedo = c.rgb * c.rgb;
    s.metallic = c.a > 0.75 ? 1.0 : 0.0;
    s.normal = normalize(inNormal);
    s.geometricNormal = s.normal;
    s.roughness = 0.45;
    s.occlusion = 0.9;
    s.emission = c.a > 0.2 && c.a < 0.75 ? vec3(9.0, 2.6, 0.5) * (c.a - 0.2) * 2.0 : vec3(0.0);
    s.translucency = 0.0;
    outColor = vec4(applyHaze(f, shadeSurface(f, s, inRelative, 1.0), inRelative), 1.0);
}
