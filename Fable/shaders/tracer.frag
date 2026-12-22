#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - tracer glow: bright core, soft halo, brighter toward the head.
#include "common.glsl"
layout(location = 0) in vec3 vRel;
layout(location = 1) in vec2 vUv;
layout(location = 2) in vec4 vColor;
layout(location = 0) out vec4 outColor; // premultiplied additive
void main() {
    float across = abs(vUv.x);
    float core = exp(-across * across * 38.0);
    float halo = exp(-across * across * 5.0) * 0.16;
    float along = clamp(vUv.y, 0.0, 1.0);
    float ends = smoothstep(-0.12, 0.05, vUv.y) * (1.0 - smoothstep(0.97, 1.1, vUv.y));
    float profile = (0.25 + 0.75 * along * along) * ends;
    vec3 col = vColor.rgb * (core + halo) * profile;
    // The core burns toward white.
    col += vec3(1.0) * core * profile * dot(vColor.rgb, vec3(0.03));
    col *= fogTransmittance(vRel);
    float cloudT = u.misc.y > 0.5 ? cloudSample(gl_FragCoord.xy * u.viewport.zw, length(vRel)).a : 1.0;
    outColor = vec4(col * cloudT, 0.0);
}
