// Exposure, bloom, restrained lens flares, filmic tone curve and display encoding.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(buffer_reference, scalar) readonly buffer Exposure { float value; float average; float sunVisibility; float unused; vec2 sunUv; };
layout(push_constant, scalar) uniform Push { FrameData frame; Exposure exposure; uint source; uint bloom; } pc;
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

vec3 toneCurve(vec3 x) { return saturate(x * (2.2 * x + 0.13) / (x * (2.15 * x + 0.63) + 0.18)); }

vec3 flares(FrameData f, vec2 uv, vec2 sun, float strength) {
    float aspect = f.viewport.x / f.viewport.y;
    vec3 sum = vec3(0.0);
    vec2 axis = vec2(0.5) - sun, scale = vec2(aspect, 1.0);
    const vec4 GHOSTS[5] = vec4[](vec4(0.55, 0.030, 0.9, 0.0), vec4(0.85, 0.055, 0.5, 1.0), vec4(1.30, 0.022, 1.0, 2.0), vec4(1.62, 0.085, 0.35, 1.0), vec4(1.95, 0.045, 0.55, 0.0));
    const vec3 TINTS[3] = vec3[](vec3(1.0, 0.72, 0.42), vec3(0.45, 0.78, 0.62), vec3(0.55, 0.62, 1.0));
    for (int i = 0; i < 5; ++i) {
        float d = length((uv - sun - axis * GHOSTS[i].x) * scale) / GHOSTS[i].y;
        sum += TINTS[int(GHOSTS[i].w)] * smoothstep(1.0, 0.82, d) * (0.35 + 0.65 * d * d) * GHOSTS[i].z * 0.035;
    }
    float r = length((uv - sun) * scale);
    sum += vec3(1.0, 0.85, 0.62) * (0.050 / (1.0 + 60.0 * r * r) + 0.030 * exp(-square((r - 0.235) / 0.016)));
    return sum * strength;
}

void main() {
    FrameData f = pc.frame;
    vec3 color = TEX_LOD(pc.source, NEAREST_CLAMP, inUv, 0.0).rgb;
    vec3 bloom = TEX_LOD(pc.bloom, LINEAR_CLAMP, inUv, 0.0).rgb;
    color = mix(color, bloom, 0.045) * pc.exposure.value;
    if (pc.exposure.sunVisibility > 0.002) color += flares(f, inUv, pc.exposure.sunUv, pc.exposure.sunVisibility);

    // Bright saturated light desaturates gradually like film.
    float l = luminance(color);
    color = mix(color, vec3(l), smoothstep(0.7, 9.0, l) * 0.55);
    vec3 mapped = toneCurve(color);
    // Gentle warm highlights and cool shadows
    float key = luminance(mapped);
    mapped *= mix(vec3(0.965, 0.99, 1.045), vec3(1.018, 1.0, 0.972), smoothstep(0.05, 0.75, key));
    vec2 q = inUv - 0.5;
    mapped *= 1.0 - 0.16 * dot(q, q);
    vec3 encoded = linearToSrgb(saturate(mapped));
    encoded += (ditherPattern(gl_FragCoord.xy, f.frameIndex) - 0.5) / 255.0;
    outColor = vec4(encoded, dot(encoded, vec3(0.299, 0.587, 0.114)));
}
