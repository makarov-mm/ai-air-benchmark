#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - tree shading: soft wrapped sun light, light passing through the crown, baked occlusion.
#include "common.glsl"
layout(location = 0) in vec3 vRel;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec4 vColor;
layout(location = 3) in vec3 vInfo;
layout(location = 0) out vec4 outColor;
void main() {
    vec3 N = normalize(vNormal);
    vec3 world = vRel + u.camPos.xyz;
    float dist = length(vRel);
    bool foliage = vColor.a > 0.05;
    vec3 L = u.sunDir.xyz;
    vec3 V = normalize(-vRel);
    float vis = sunVisibility(vRel, N);
    vec3 color;
    if (foliage) {
        float tint = vInfo.x;
        vec3 broad = mix(vec3(0.050, 0.105, 0.028), vec3(0.105, 0.150, 0.040), tint);
        vec3 conifer = mix(vec3(0.022, 0.058, 0.030), vec3(0.045, 0.085, 0.040), tint);
        vec3 albedo = mix(broad, conifer, step(0.5, vInfo.y));
        // Leaf clumps: break up the smooth crown.
        vec4 n = texture(uNoise, world.xz * 0.11 + world.y * 0.17);
        vec4 n2 = texture(uNoise, world.xz * 0.47 + world.y * 0.31);
        float clump = n.b * 0.6 + n2.g * 0.4;
        float fade = 1.0 - smoothstep(120.0, 500.0, dist);
        albedo *= mix(1.0, 0.55 + 0.9 * clump, 0.8 * fade + 0.2);
        N = normalize(N + (vec3(n2.r, n2.a, n2.b) - 0.5) * 0.7 * fade);
        float occ = mix(1.0, vColor.r, 0.85) * (0.75 + 0.25 * clump);
        float wrap = saturate((dot(N, L) + 0.35) / 1.35);
        float through = pow(saturate(dot(-V, L)), 3.0) * saturate(0.6 - dot(N, L) * 0.5);
        vec3 sun = u.sunColor.rgb * vis * (wrap * 0.82 / PI * occ + through * 0.16 * vec3(1.0, 1.15, 0.5));
        vec3 amb = ambientDiffuse(N) * occ;
        color = albedo * (sun + amb);
        // Faint sheen on leaves facing the sun.
        vec3 H = normalize(V + L);
        color += u.sunColor.rgb * vis * pow(saturate(dot(N, H)), 18.0) * 0.012 * occ;
    } else {
        vec3 albedo = vColor.rgb * (0.8 + 0.4 * texture(uNoise, vec2(world.x + world.z, world.y) * 0.9).r);
        float nl = saturate(dot(N, L));
        color = albedo * (u.sunColor.rgb * vis * nl / PI + ambientDiffuse(N) * 0.55);
    }
    color = applyFog(color, vRel);
    color = applyClouds(color, gl_FragCoord.xy * u.viewport.zw, dist);
    outColor = vec4(color, 1.0);
}
