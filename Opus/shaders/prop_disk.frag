// Swept propeller: dark translucent film, faint tip ring and slow, soft streaks that follow the rotation.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "lighting.glsl"
#include "cloud_fog.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; vec3 center; float radius; vec3 right; float opacity; vec3 up; float phase; vec3 tip; float speed; } pc;
layout(location = 0) in vec3 inRelative;
layout(location = 1) in vec2 inDisk;
layout(location = 0) out vec4 outColor;

void main() {
    FrameData f = pc.frame;
    float r = length(inDisk);
    if (r > 1.0 || r < 0.09) discard;
    // Time average of the blade coverage: chord divided by circumference
    float solidity = 3.0 * mix(0.13, 0.085, smoothstep(0.4, 1.0, r)) / (2.0 * PI * max(r, 0.16));
    float angle = atan(inDisk.y, inDisk.x) + pc.phase;
    float streak = pow(0.5 + 0.5 * cos(angle * 3.0), 3.0) * 1.1 + 0.55;
    float edge = smoothstep(1.0, 0.985, r) * smoothstep(0.09, 0.16, r);
    float ring = smoothstep(0.895, 0.915, r) * smoothstep(1.0, 0.985, r);
    float alpha = saturate(solidity * streak * 0.95) * edge * pc.opacity;
    vec3 n = normalize(cross(pc.right, pc.up));
    if (dot(n, inRelative) > 0.0) n = -n;
    float sunlight = cloudShadow(f, f.camera + inRelative) * sunShadow(f, inRelative, n);
    vec3 light = f.sunColor * sunlight * (0.25 + 0.75 * abs(dot(n, f.sunDirection))) / PI + ambientDiffuse(f, n);
    // Broad sheen from the twisted blades
    vec3 sheen = f.sunColor * sunlight * 0.035 * pow(saturate(1.0 - abs(dot(normalize(inRelative), f.sunDirection) * 0.8)), 3.0);
    vec3 color = mix(vec3(0.028, 0.029, 0.032), pc.tip, ring) * light + sheen;
    alpha = max(alpha, ring * 0.042 * pc.opacity);
    vec3 t = hazeTransmittance(f, inRelative);
    float visible = cloudVisibility(f, inRelative);
    outColor = vec4((color * t + hazeColor(f, normalize(inRelative)) * (1.0 - t)) * alpha * visible, alpha * visible);
}
