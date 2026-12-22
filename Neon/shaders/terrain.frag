#version 450
#include "common.glsl"

layout(set = 1, binding = 0) uniform sampler2D uDetailAlb;
layout(set = 1, binding = 1) uniform sampler2D uDetailNorm;
layout(set = 1, binding = 2) uniform sampler2D uDetailOrm;

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inBiome;

layout(location = 0) out vec4 outColor;

float Hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float ValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(Hash21(i), Hash21(i + vec2(1.0, 0.0)), f.x),
               mix(Hash21(i + vec2(0.0, 1.0)), Hash21(i + vec2(1.0, 1.0)), f.x), f.y);
}

float Fbm(vec2 p) {
    float v = 0.0, a = 0.5;
    mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
    for (int i = 0; i < 4; ++i) {
        v += a * ValueNoise(p);
        p = rot * p * 2.07 + vec2(17.1, 31.7);
        a *= 0.5;
    }
    return v;
}

void main() {
    float h = inWorldPos.y;
    vec3 N = normalize(inNormal);
    float viewDist = length(g.cameraPosTime.xyz - inWorldPos);

    // Organic rotated multi-frequency world-space detail (ZERO square tiles or repetition at any altitude!)
    vec2 pW = inWorldPos.xz;
    float macroVar   = Fbm(pW * 0.0014);
    float midVar     = Fbm(pW * 0.0068 + vec2(5.2, -3.7));
    float fineVar    = Fbm(pW * 0.048  - vec2(2.1,  8.4));
    float tuftNoise  = ValueNoise(pW * 0.35);

    // Organic curved meadow / golden heath patches (no axis-aligned square checkerboard!)
    vec2 warpP = pW * 0.0022 + vec2(macroVar, midVar) * 1.4;
    float meadowVar = Fbm(warpP);

    vec3 wetSand     = vec3(0.28, 0.25, 0.19);
    vec3 drySand     = vec3(0.54, 0.48, 0.36);
    vec3 lushGrass   = vec3(0.16, 0.25, 0.11);
    vec3 dryHeath    = vec3(0.27, 0.27, 0.14);
    vec3 forestDark  = vec3(0.09, 0.16, 0.08);
    vec3 cliffRock   = vec3(0.27, 0.26, 0.24);
    vec3 alpineRock  = vec3(0.37, 0.36, 0.34);
    vec3 dirtRoad    = vec3(0.35, 0.30, 0.23);

    // Grass & coastal meadow variation (even on airfield shoulder grass, keep lively organic variation!)
    vec3 grassCol = mix(lushGrass, dryHeath, smoothstep(0.32, 0.72, meadowVar));
    grassCol *= (0.82 + 0.36 * midVar);

    // Dense coastal forest canopy floor patches (reads naturally as wooded hills from 2000 m!)
    float forestMask = smoothstep(0.46, 0.64, macroVar) * smoothstep(20.0, 52.0, h) * (1.0 - smoothstep(185.0, 270.0, h));
    grassCol = mix(grassCol, forestDark, forestMask * 0.80 * (1.0 - inBiome.g));

    // Shoreline beach sand transition
    float beachMask = 1.0 - smoothstep(1.2, 6.8, h);
    vec3 sandCol = mix(wetSand, drySand, smoothstep(-0.2, 2.4, h));
    vec3 albedo = mix(grassCol, sandCol, beachMask);

    // Steep rocky cliffs & 420 m ridge outcrops
    float slopeRock = smoothstep(0.86, 0.64, N.y);
    float highRock  = smoothstep(155.0, 280.0, h + (macroVar - 0.5) * 70.0);
    float rockMask  = clamp(max(slopeRock, highRock), 0.0, 1.0);
    vec3 rockCol = mix(cliffRock, alpineRock, smoothstep(130.0, 340.0, h)) * (0.80 + 0.40 * fineVar);
    albedo = mix(albedo, rockCol, rockMask);

    // Winding coastal & village roads (never submerged!)
    if (h > 1.2) {
        albedo = mix(albedo, dirtRoad * (0.88 + 0.24 * fineVar), inBiome.r * 0.88);
    }

    // Fine close-range turf/pebble breakup
    float closeFade = 1.0 - smoothstep(80.0, 700.0, viewDist);
    albedo *= mix(0.90 + 0.20 * fineVar, 0.82 + 0.36 * mix(fineVar, tuftNoise, 0.45), closeFade);

    // Analytical procedural surface micro-normal (completely seamless, no UV tile artifacts!)
    float eps = mix(2.5, 0.35, closeFade);
    float hC = Fbm(pW * mix(0.025, 0.12, closeFade));
    float hX = Fbm((pW + vec2(eps, 0.0)) * mix(0.025, 0.12, closeFade));
    float hZ = Fbm((pW + vec2(0.0, eps)) * mix(0.025, 0.12, closeFade));
    float bumpStr = mix(0.30, 0.65, rockMask) * (0.5 + 0.5 * closeFade);
    vec3 Nsurf = normalize(N + vec3((hC - hX) * bumpStr, 0.0, (hC - hZ) * bumpStr));

    float roughness = mix(0.90, 0.38, clamp(1.0 - smoothstep(-0.5, 1.8, h), 0.0, 1.0));
    vec3 V = normalize(g.cameraPosTime.xyz - inWorldPos);
    vec3 L = normalize(g.sunDirIntensity.xyz);
    vec3 H = normalize(V + L);

    float shadow = SampleCascadedShadow(inWorldPos, Nsurf, viewDist);
    float cloudSh = EvalCloudShadow(inWorldPos);
    float vis = shadow * cloudSh;

    float ndl = max(dot(Nsurf, L), 0.0);
    float specAmt = DistributionGGX(Nsurf, H, roughness) * 0.035 * ndl;
    vec3 sunRad = g.sunColorExposure.rgb * g.sunDirIntensity.w;
    vec3 direct = (albedo / PI + vec3(specAmt)) * sunRad * ndl * vis;

    // Cool blue shadow fill
    vec3 skyFill = mix(vec3(0.10, 0.13, 0.15), vec3(0.24, 0.36, 0.60), Nsurf.y * 0.5 + 0.5);
    vec3 ambient = albedo * skyFill * 0.62;
    vec3 flashes = EvalDynamicFlashes(inWorldPos, Nsurf, albedo);

    vec3 color = direct + ambient + flashes;
    color = ApplyAerialPerspective(color, inWorldPos);
    outColor = vec4(color, 1.0);
}
