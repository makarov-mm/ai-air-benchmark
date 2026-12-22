#version 450
#include "common.glsl"

layout(set = 1, binding = 0) uniform sampler2D uDetailAlb;
layout(set = 1, binding = 1) uniform sampler2D uDetailNorm;

layout(location = 0) in vec3 inWorldPos;
layout(location = 0) out vec4 outColor;

// Pure analytical multi-directional wind-driven ocean wave slope + foam (ZERO texture grid tiling!)
float Hash21(vec2 p) {
    p = fract(p * vec2(127.1, 311.7));
    p += dot(p, p + 19.19);
    return fract(p.x * p.y);
}

float WaveNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(Hash21(i), Hash21(i + vec2(1, 0)), f.x),
               mix(Hash21(i + vec2(0, 1)), Hash21(i + vec2(1, 1)), f.x), f.y);
}

// Multi-scale non-repeating Gerstner + rotated noise ocean height & analytical gradient!
vec3 EvalOceanHeightAndGrad(vec2 xz, float t, float dist) {
    float h = 0.0;
    vec2 grad = vec2(0.0);

    // 6 irrational-ratio wind-driven wave trains traveling generally southward (+Z from 3 m/s north wind)
    const vec2 dirs[6] = vec2[](
        vec2( 0.14,  0.99),
        vec2(-0.36,  0.93),
        vec2( 0.52,  0.85),
        vec2(-0.68,  0.73),
        vec2( 0.84,  0.54),
        vec2(-0.24,  0.97)
    );
    const float freqs[6]  = float[](0.038, 0.073, 0.135, 0.265, 0.520, 1.080);
    const float amps[6]   = float[](0.30,  0.19,  0.11,  0.055, 0.026, 0.011);
    const float speeds[6] = float[](1.45,  1.95,  2.45,  3.10,  3.90,  4.80);

    for (int i = 0; i < 6; ++i) {
        // Smooth distance-based Nyquist filter eliminates specular shimmer on distant waves!
        float maxDist = 4200.0 / (freqs[i] * 8.0 + 0.18);
        float fade = 1.0 - smoothstep(maxDist * 0.25, maxDist, dist);
        if (fade <= 0.001) continue;

        float phase = dot(xz, dirs[i]) * freqs[i] - t * speeds[i];
        float s = sin(phase);
        float c = cos(phase);
        // Subtle sharpened Trochoidal wave crests
        float crest = s + 0.22 * sin(phase * 2.0);
        float dCrest = (c + 0.44 * cos(phase * 2.0)) * freqs[i];

        h += crest * amps[i] * fade;
        grad += dirs[i] * (dCrest * amps[i] * fade);
    }

    // Organic high-frequency capillary ripple FBM near camera (rotated non-repeating!)
    float rippleFade = 1.0 - smoothstep(180.0, 2600.0, dist);
    if (rippleFade > 0.01) {
        vec2 drift = vec2(0.0, -t * 1.6);
        vec2 pA = (xz + drift) * 0.17;
        vec2 pB = (xz * mat2(0.76, -0.65, 0.65, 0.76) + drift * 1.4) * 0.39;
        float e = 0.25;
        float n0 = WaveNoise(pA) + 0.5 * WaveNoise(pB);
        float nx = WaveNoise(pA + vec2(e, 0.0)) + 0.5 * WaveNoise(pB + vec2(e, 0.0));
        float nz = WaveNoise(pA + vec2(0.0, e)) + 0.5 * WaveNoise(pB + vec2(0.0, e));
        grad += vec2(nx - n0, nz - n0) * (0.24 * rippleFade);
    }

    return vec3(h, grad.x, grad.y);
}

// Smooth coastal depth proxy (only tints shallow waters right next to shores — zero harsh rings!)
float CoastalShallowFactor(vec2 xz) {
    float east = xz.x;
    float north = -xz.y;
    float dHome = length((vec2(east, north) - vec2(-120.0, -80.0)) / vec2(1580.0, 1500.0));
    float dEast = length((vec2(east, north) - vec2(1150.0, 1450.0)) / vec2(570.0, 550.0));
    float dNorth = length((vec2(east, north) - vec2(350.0, 6300.0)) / vec2(2120.0, 1560.0));
    float dMin = min(min(dHome, dEast), dNorth);
    return 1.0 - smoothstep(0.92, 1.32, dMin);
}

void main() {
    float t = g.cameraPosTime.w;
    vec3 camToP = inWorldPos - g.cameraPosTime.xyz;
    float dist = length(camToP);
    vec3 V = -camToP / max(dist, 0.001);

    vec3 wg = EvalOceanHeightAndGrad(inWorldPos.xz, t, dist);
    // Modulate slope strength gently with distance for silky horizon reflection
    float slopeGain = mix(1.35, 0.45, smoothstep(500.0, 14000.0, dist));
    vec3 N = normalize(vec3(-wg.y * slopeGain, 1.0, -wg.z * slopeGain));

    vec3 L = normalize(g.sunDirIntensity.xyz);
    vec3 H = normalize(V + L);

    float ndv = max(dot(N, V), 0.001);
    float fresnel = 0.02 + 0.98 * pow(1.0 - ndv, 5.0);

    // Rich deep blue-green sea color with subtle coastal turquoise transition near islands
    float shallow = CoastalShallowFactor(inWorldPos.xz);
    vec3 deepSea    = vec3(0.012, 0.058, 0.105);
    vec3 coastalSea = vec3(0.032, 0.155, 0.185);
    vec3 waterBody  = mix(deepSea, coastalSea, shallow * 0.72);

    // Subtle sunlit turquoise subsurface scatter on wave crests
    float sss = pow(max(dot(V, -L + N * 0.50), 0.0), 5.0) * clamp(wg.x * 1.4 + 0.4, 0.0, 1.0);
    waterBody += vec3(0.025, 0.14, 0.13) * sss;

    // Sky + dynamic cubemap reflections
    vec3 R = reflect(-V, N);
    R.y = max(R.y, 0.015);
    vec3 skyRefl = EvalProceduralSky(R, false);
    if (g.qualityParams.z >= 1.0) {
        vec3 cubeRefl = textureLod(uEnvCubemap, R, mix(0.3, 1.8, clamp(dist / 9000.0, 0.0, 1.0))).rgb;
        skyRefl = mix(skyRefl, cubeRefl, 0.38);
    }

    // Broken sparkling path of afternoon sun across waves (anti-aliased roughness vs distance!)
    float sunRough = clamp(0.055 + dist * 0.000014, 0.055, 0.22);
    float D = DistributionGGX(N, H, sunRough);
    float ndl = max(dot(N, L), 0.0);
    float cloudSh = EvalCloudShadow(inWorldPos);
    float shadow  = SampleCascadedShadow(inWorldPos, N, dist);
    vec3 sunGlitter = g.sunColorExposure.rgb * g.sunDirIntensity.w * D * 0.095 * ndl * cloudSh * shadow;

    // Subtle natural wind whitecaps on sharpest isolated crests + coastal breaking surf (never striped bands!)
    float capNoise = WaveNoise(inWorldPos.xz * 0.055 - vec2(0.0, t * 0.8)) *
                     WaveNoise(inWorldPos.xz * 0.17 + vec2(3.7, -t * 1.1));
    float crest = smoothstep(0.42, 0.68, wg.x * 0.65 + capNoise * 0.65);
    float whitecap = crest * 0.20 * (1.0 - smoothstep(500.0, 5200.0, dist));
    float surfEdge = smoothstep(0.86, 0.99, shallow) * (0.45 + 0.55 * sin(shallow * 26.0 - t * 2.4 + capNoise * 5.0));
    float foam = clamp(whitecap + surfEdge * 0.42, 0.0, 0.68);

    vec3 col = mix(waterBody * (0.58 + 0.42 * cloudSh), skyRefl, clamp(fresnel * 1.05, 0.04, 0.92));
    col += sunGlitter;
    vec3 foamCol = g.sunColorExposure.rgb * g.sunDirIntensity.w * 0.32 * cloudSh + g.skyHorizonColor.rgb * 0.34;
    col = mix(col, foamCol, foam);
    col += EvalDynamicFlashes(inWorldPos, N, vec3(0.22, 0.32, 0.38));

    col = ApplyAerialPerspective(col, inWorldPos);
    outColor = vec4(col, 1.0);
}
