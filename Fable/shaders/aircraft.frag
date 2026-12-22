#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - airframe surfaces: baked paint atlas (color, metalness, roughness, relief), scorching, lights.
#include "common.glsl"
layout(location = 0) in vec3 vRel;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec2 vUv;
layout(location = 3) in vec4 vColor;
layout(location = 4) in vec3 vLocal;
layout(location = 0) out vec4 outColor;
layout(set = 1, binding = 0, std140) uniform Parts { mat4 m[48]; vec4 info; vec4 info2; } parts;
layout(set = 1, binding = 1) uniform sampler2D uPaint;       // rgb color, a metalness
layout(set = 1, binding = 2) uniform sampler2D uPaintNormal; // xy tangent normal, z roughness, w occlusion

void main() {
    vec4 paint = texture(uPaint, vUv);
    vec4 nm = texture(uPaintNormal, vUv);
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) N = -N;
    float dist = length(vRel);

    // Tangent frame from the screen-space derivatives of position and texture coordinates:
    // solve  dP = T du + B dv  for T and B, then make both perpendicular to the normal.
    vec3 dp1 = dFdx(vRel), dp2 = dFdy(vRel);
    vec2 d1 = dFdx(vUv), d2 = dFdy(vUv);
    float det = d1.x * d2.y - d1.y * d2.x;
    if (abs(det) > 1e-14) {
        vec3 T = (dp1 * d2.y - dp2 * d1.y) / det;
        vec3 B = (dp2 * d1.x - dp1 * d2.x) / det;
        T -= N * dot(N, T);
        B -= N * dot(N, B);
        float lt = dot(T, T), lb = dot(B, B);
        if (lt > 1e-20 && lb > 1e-20) {
            vec2 tn = (nm.xy * 2.0 - 1.0) * (1.0 - smoothstep(60.0, 220.0, dist));
            N = normalize(N + T * inversesqrt(lt) * tn.x + B * inversesqrt(lb) * tn.y);
        }
    }

    vec3 albedo = paint.rgb;
    float metal = paint.a;
    float rough = nm.z;
    float ao = nm.w;
    vec3 emissive = vec3(0.0);
    if (nm.w < 0.01) {
        // Emissive swatch: navigation lights (off on wrecks and debris).
        emissive = albedo * 9.0 * parts.info2.z;
        albedo *= 0.3;
        ao = 1.0;
    }
    // Scorching and soot from fire and battle damage.
    float scorch = parts.info.z;
    if (scorch > 0.0) {
        vec4 n1 = texture(uNoise, vLocal.xz * 0.21 + vLocal.y * 0.37 + parts.info2.y * 7.0);
        vec4 n2 = texture(uNoise, vLocal.zy * 0.83 + vLocal.x * 0.61);
        float mask = smoothstep(1.0 - scorch * 1.05, 1.15 - scorch * 0.9, n1.r * 0.65 + n2.g * 0.45);
        albedo = mix(albedo, vec3(0.012, 0.011, 0.010), mask * 0.9);
        rough = mix(rough, 0.92, mask);
        metal = mix(metal, 0.0, mask * 0.85);
    }

    Surface s;
    s.albedo = albedo;
    s.normal = N;
    s.roughness = rough;
    s.metallic = metal;
    s.ao = ao;
    s.emissive = emissive;
    float vis = sunVisibility(vRel, N);
    vec3 color = shadeSurface(s, vRel, vis, true);
    color = applyFog(color, vRel);
    color = applyClouds(color, gl_FragCoord.xy * u.viewport.zw, dist);
    outColor = vec4(color, 1.0);
}
