#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - bullet holes, scorch marks and chipped paint.
#include "common.glsl"
layout(location = 0) in vec3 vRel;
layout(location = 1) in vec2 vUv;
layout(location = 2) in vec3 vInfo;
layout(location = 0) out vec4 outColor;
void main() {
    float r = length(vUv);
    if (r > 1.0) discard;
    float ang = atan(vUv.y, vUv.x);
    float seed = vInfo.y * 37.0;
    float jag = 0.5 + 0.5 * sin(ang * 5.0 + seed) * 0.6 + 0.4 * sin(ang * 11.0 + seed * 1.7) * 0.5;
    vec3 col;
    float alpha;
    vec3 light = u.sunColor.rgb * 0.22 + ambientDiffuse(vec3(0.0, 1.0, 0.0));
    if (vInfo.x < 0.5) {
        // Bullet hole: dark puncture, torn bright metal lip, chipped paint around it.
        float hole = 1.0 - smoothstep(0.20, 0.27, r + (jag - 0.5) * 0.06);
        float lip = (1.0 - smoothstep(0.30, 0.50, r + (jag - 0.5) * 0.20)) * (1.0 - hole);
        float chip = (1.0 - smoothstep(0.45, 0.95, r + (jag - 0.5) * 0.45)) * (1.0 - hole) * (1.0 - lip);
        col = vec3(0.004) * hole + vec3(0.42, 0.43, 0.45) * light * lip + vec3(0.10, 0.10, 0.10) * light * chip;
        alpha = hole + lip * 0.95 + chip * 0.55;
    } else if (vInfo.x < 1.5) {
        // Scorch: soft dark smudge.
        float s = (1.0 - smoothstep(0.15, 1.0, r + (jag - 0.5) * 0.3));
        col = vec3(0.008, 0.007, 0.006) * s;
        alpha = s * 0.85;
    } else {
        float chip = 1.0 - smoothstep(0.35, 0.8, r + (jag - 0.5) * 0.5);
        col = vec3(0.40, 0.41, 0.43) * light * chip;
        alpha = chip * 0.8;
    }
    alpha *= vInfo.z;
    col = col / max(alpha, 1e-4) * 1.0;
    float t = fogTransmittance(vRel);
    col = col * t + fogColor(normalize(vRel)) * (1.0 - t);
    outColor = vec4(col, clamp(alpha, 0.0, 1.0));
}
