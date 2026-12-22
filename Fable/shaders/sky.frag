#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - procedural sky with solar disk; clouds are composited from the cloud layer.
#include "common.glsl"
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;
void main() {
    vec4 clip = vec4(vUv * 2.0 - 1.0, 0.0001, 1.0);
    vec4 rel = u.invViewProj * clip;
    vec3 dir = normalize(rel.xyz / rel.w);
    vec3 col = skyBase(dir);
#ifndef ENV_CAPTURE
    col += sunDisk(dir);
    col = applyClouds(col, gl_FragCoord.xy * u.viewport.zw, 1.0e7);
#else
    // Cheap cloud impression for the reflection capture: project the weather map on the cloud layer.
    if (dir.y > 0.02) {
        float t = (1100.0 - u.camPos.y) / dir.y;
        if (t > 0.0 && t < 60000.0) {
            vec3 w = weatherAt(u.camPos.xz + dir.xz * t);
            float cover = smoothstep(0.25, 0.7, w.r) * exp(-t / 30000.0);
            float lit = 0.55 + 0.45 * saturate(dot(dir, u.sunDir.xyz) * 0.5 + 0.5);
            vec3 cloudCol = u.sunColor.rgb * 0.11 * lit + u.skyZenith.rgb * 0.6;
            col = mix(col, cloudCol, cover * 0.85);
        }
    }
#endif
    outColor = vec4(col, 1.0);
}
