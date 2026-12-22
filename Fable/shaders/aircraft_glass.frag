#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - translucent aircraft parts: canopy glazing and the blurred propeller disks.
#include "common.glsl"
layout(location = 0) in vec3 vRel;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec2 vUv;
layout(location = 3) in vec4 vColor;
layout(location = 4) in vec3 vLocal;
layout(location = 0) out vec4 outColor; // premultiplied
layout(set = 1, binding = 0, std140) uniform Parts { mat4 m[48]; vec4 info; vec4 info2; } parts;

void main() {
    float dist = length(vRel);
    vec3 V = normalize(-vRel);
    vec3 N = normalize(vNormal);
    if (vColor.a > 0.5) {
        // Propeller disk: vUv.x is the radius fraction, vUv.y the angle fraction.
        float opacity = vColor.r > 0.5 ? parts.info.y : parts.info.x;
        if (opacity <= 0.001) discard;
        float r = vUv.x;
        float blades = 0.10 + 0.34 * pow(1.0 - r, 1.5) + 0.06 * smoothstep(0.55, 0.9, r);
        // Faint stroboscopic bands that drift slowly.
        float strobe = 0.5 + 0.5 * sin((vUv.y * 3.0 - parts.info2.w * 0.37) * 6.2831853);
        blades *= 0.9 + 0.22 * strobe * (1.0 - r);
        float ring = smoothstep(0.905, 0.925, r) * (1.0 - smoothstep(0.955, 0.972, r));
        float hub = 1.0 - smoothstep(0.0, 0.2, r);
        float a = clamp(blades * 0.62 + hub * 0.35, 0.0, 0.85) * opacity;
        vec3 L = u.sunDir.xyz;
        float facing = abs(dot(N, L));
        vec3 lightIn = u.sunColor.rgb * (0.25 * facing + 0.05) / PI + ambientDiffuse(vec3(0.0, 1.0, 0.0)) * 0.6;
        vec3 bladeColor = vec3(0.045, 0.045, 0.05) * lightIn * 3.0;
        vec3 tipColor = vec3(0.85, 0.62, 0.05) * lightIn * 3.0;
        float ringA = ring * 0.075 * opacity;
        // Sun flash across the disk when the blades face the light.
        vec3 H = normalize(V + L);
        float flash = pow(saturate(abs(dot(N, H))), 60.0) * 0.5 * opacity * (0.3 + 0.7 * r);
        vec3 col = bladeColor * a + tipColor * ringA + u.sunColor.rgb * flash * 0.08;
        float alpha = clamp(a + ringA, 0.0, 0.9);
        float fogT = fogTransmittance(vRel);
        col = col * fogT + fogColor(-V) * (1.0 - fogT) * alpha;
        outColor = vec4(col, alpha);
        return;
    }
    if (!gl_FrontFacing) discard;
    // Glazing: mostly clear, reflecting the sky at grazing angles, with a sharp sun highlight.
    float NoV = max(dot(N, V), 1e-3);
    float fres = 0.045 + 0.955 * pow(1.0 - NoV, 5.0);
    vec3 R = reflect(-V, N);
    vec3 env = envSpecular(R, 0.04);
    vec3 L = u.sunDir.xyz;
    vec3 H = normalize(V + L);
    float vis = sunShadowCsm(vRel, N);
    float spec = distGGX(saturate(dot(N, H)), 0.004) * 0.04 * saturate(dot(N, L)) * vis;
    vec3 col = env * fres + u.sunColor.rgb * min(spec, 40.0);
    // Slight tint and dust so that the canopy reads as a surface.
    float dust = texture(uNoise, vLocal.xz * 1.9 + vLocal.y).r;
    float alpha = clamp(fres + 0.10 + 0.05 * dust, 0.0, 1.0);
    col += vec3(0.030, 0.038, 0.036) * (ambientDiffuse(N) + u.sunColor.rgb * saturate(dot(N, L)) * vis * 0.3) * (0.6 + 0.8 * dust) * 0.5;
    float fogT = fogTransmittance(vRel);
    col = col * fogT + fogColor(-V) * (1.0 - fogT) * alpha;
    outColor = vec4(col, alpha);
}
