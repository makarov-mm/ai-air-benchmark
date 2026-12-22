#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - terrain surface: land cover, fields, roads, the airfield pavement with its markings.
#include "common.glsl"
layout(location = 0) in vec3 vRel;
layout(location = 0) out vec4 outColor;

float aaStep(float edge, float x) {
    float w = max(fwidth(x), 1e-4);
    return saturate((x - edge) / w + 0.5);
}
// 1 inside [lo, hi] with antialiased edges.
float aaBand(float lo, float hi, float x) { return aaStep(lo, x) * (1.0 - aaStep(hi, x)); }

float glyph(int index, vec2 g) {
    if (g.x < 0.0 || g.x > 1.0 || g.y < 0.0 || g.y > 1.0) return 0.0;
    vec4 r = u.digitRects[index];
    vec2 uv = vec2(mix(r.x, r.z, g.x), mix(r.w, r.y, g.y));
    float d = textureLod(uFont, uv, 0.0).r;
    float w = max(fwidth(g.x) * 1.5, 0.02);
    return smoothstep(0.5 - w, 0.5 + w, d);
}

// Paint of one runway end. 'n' runs from the pavement end toward the runway center, 'x' is the lateral offset
// as seen by a pilot approaching that end (positive to the right).
float runwayEndMarks(float x, float n, int leftDigit, int rightDigit) {
    float m = 0.0;
    // Arrows of the displaced threshold.
    for (int i = 0; i < 3; ++i) {
        float base = 28.0 + float(i) * 30.0;
        float shaft = aaBand(base, base + 14.0, n) * (1.0 - aaStep(0.35, abs(x)));
        float t = (n - (base + 14.0)) / 6.0;
        float head = aaBand(base + 14.0, base + 20.0, n) * (1.0 - aaStep((1.0 - t) * 1.8, abs(x)));
        m = max(m, max(shaft, head));
    }
    // Threshold bar and the "piano keys".
    m = max(m, aaBand(120.0, 123.0, n) * (1.0 - aaStep(19.0, abs(x))));
    float ax = abs(x);
    float key = aaBand(128.0, 158.0, n) * aaBand(2.0, 18.2, ax);
    float keyPattern = aaBand(0.0, 1.8, mod(ax - 2.0, 3.6));
    m = max(m, key * keyPattern);
    // Runway designator, 18 m tall.
    vec2 gl = vec2((x + 8.2) / 6.6, (n - 170.0) / 18.0);
    vec2 gr = vec2((x - 1.6) / 6.6, (n - 170.0) / 18.0);
    m = max(m, max(glyph(leftDigit, gl), glyph(rightDigit, gr)));
    // Touchdown zone and aiming point marks.
    for (int i = 0; i < 3; ++i) {
        float base = 240.0 + float(i) * 75.0;
        float bars = i == 1 ? aaBand(4.5, 10.5, ax) : aaBand(5.0, 6.8, mod(ax - 5.0, 2.6) + 5.0) * aaBand(5.0, 12.4, ax);
        m = max(m, aaBand(base, base + (i == 1 ? 45.0 : 22.0), n) * bars);
    }
    return m;
}

void main() {
    vec3 world = vRel + u.camPos.xyz;
    float dist = length(vRel);
    vec2 xz = world.xz;

    // ---- Normal from the height field at a level of detail matching the pixel footprint ----
    float footprint = max(length(dFdx(xz)), length(dFdy(xz)));
    float lod = clamp(log2(max(footprint, 1e-3) / 4.0) + 0.5, 0.0, 7.0);
    float e = 4.0 * exp2(lod);
    float hl = terrainHeightLod(xz - vec2(e, 0.0), lod), hr = terrainHeightLod(xz + vec2(e, 0.0), lod);
    float hd = terrainHeightLod(xz - vec2(0.0, e), lod), hu = terrainHeightLod(xz + vec2(0.0, e), lod);
    vec3 N = normalize(vec3(hl - hr, 2.0 * e, hd - hu));
    float slope = 1.0 - N.y;

    // ---- Noise at several scales (macro variation hides tiling) ----
    vec4 nMacro = texture(uNoise, xz / 1700.0);
    vec4 nMid = texture(uNoise, xz / 190.0 + nMacro.xy * 0.2);
    vec4 nFine = texture(uNoise, xz / 17.0);
    vec4 nMicro = texture(uNoise, xz / 2.3);
    float nearFade = 1.0 - smoothstep(60.0, 420.0, dist);
    float microFade = 1.0 - smoothstep(8.0, 60.0, dist);

    vec4 feat = (fineWeight(xz) > 0.0) ? texture(uFeature, fineUv(xz)) : vec4(0.0);
    feat *= fineWeight(xz);

    // ---- Land cover ----
    vec3 grassA = vec3(0.105, 0.160, 0.050), grassB = vec3(0.175, 0.205, 0.075), grassDry = vec3(0.250, 0.230, 0.110);
    vec3 albedo = mix(grassA, grassB, smoothstep(0.3, 0.7, nMacro.r));
    albedo = mix(albedo, grassDry, smoothstep(0.55, 0.85, nMid.g) * 0.55);
    albedo *= 0.82 + 0.36 * nFine.b * nearFade + 0.1 * (nMid.r - 0.5);
    albedo *= 1.0 + (nMicro.r - 0.5) * 0.5 * microFade;
    float roughness = 0.92;

    // Outer islands: forest on the lower slopes.
    if (fineWeight(xz) <= 0.0) {
        float woods = smoothstep(0.35, 0.6, nMid.r + nMacro.g * 0.5) * smoothstep(8.0, 40.0, world.y) * (1.0 - smoothstep(320.0, 520.0, world.y));
        albedo = mix(albedo, vec3(0.045, 0.085, 0.040), woods * 0.85);
    }

    // Fields: crop colors by plot, furrows close up.
    if (feat.g > 0.004) {
        float tone = feat.g * 255.0;
        float kind = fract(tone * 0.6180339);
        vec3 crop = kind < 0.3 ? vec3(0.150, 0.230, 0.060) : (kind < 0.55 ? vec3(0.420, 0.350, 0.130) : (kind < 0.8 ? vec3(0.230, 0.160, 0.095) : vec3(0.330, 0.300, 0.150)));
        crop *= 0.85 + 0.3 * fract(tone * 0.371);
        float ang = fract(tone * 0.137) * 3.14159;
        float furrow = sin(dot(xz, vec2(cos(ang), sin(ang))) * 2.6) * 0.5 + 0.5;
        crop *= mix(1.0, 0.78 + 0.3 * furrow, nearFade);
        crop *= 0.9 + 0.2 * nMid.b;
        albedo = mix(albedo, crop, smoothstep(0.0, 0.02, feat.g));
    }

    // Forest floor and, at a distance, the canopy seen from above.
    float forest = feat.b;
    if (forest > 0.01) {
        float canopy = smoothstep(350.0, 1500.0, dist);
        vec3 floorCol = vec3(0.075, 0.105, 0.045);
        vec3 canopyCol = vec3(0.040, 0.085, 0.038) * (0.7 + 0.6 * nFine.g);
        float cover = smoothstep(0.15, 0.6, forest);
        albedo = mix(albedo, mix(floorCol, canopyCol, canopy), cover * mix(0.55, 0.95, canopy));
        // Crowns catch the light unevenly: perturb the normal a little far away.
        N = normalize(N + vec3(nFine.r - 0.5, 0.0, nFine.a - 0.5) * 0.9 * cover * canopy);
    }

    // Rock on steep ground, sand near the waterline.
    float rock = smoothstep(0.16, 0.34, slope + (nMid.a - 0.5) * 0.08);
    vec3 rockCol = mix(vec3(0.19, 0.175, 0.155), vec3(0.30, 0.285, 0.26), nFine.g) * (0.8 + 0.4 * nMid.b);
    albedo = mix(albedo, rockCol, rock);
    float sand = (1.0 - smoothstep(1.4, 3.4, world.y + (nMid.r - 0.5) * 1.5)) * (1.0 - rock);
    vec3 sandCol = mix(vec3(0.52, 0.47, 0.36), vec3(0.64, 0.59, 0.46), nFine.r);
    sandCol = mix(sandCol * 0.55, sandCol, smoothstep(0.1, 0.9, world.y)); // wet sand at the waterline
    albedo = mix(albedo, sandCol, sand);
    // Sea bed just below the surface (seen through the shallows by the ocean shader only as color).
    if (world.y < 0.0) albedo = mix(albedo, vec3(0.20, 0.22, 0.17), 0.6);

    // Bare, trodden ground around buildings.
    albedo = mix(albedo, vec3(0.30, 0.26, 0.20) * (0.85 + 0.3 * nFine.b), smoothstep(0.1, 0.8, feat.a) * 0.9);

    // Roads: gravel with two wheel tracks.
    float roadDist = (1.0 - feat.r) * 16.0;
    float road = 1.0 - smoothstep(2.6, 3.9, roadDist);
    if (road > 0.0) {
        vec3 gravel = vec3(0.40, 0.37, 0.31) * (0.85 + 0.3 * nFine.a);
        float ruts = smoothstep(0.45, 0.0, abs(roadDist - 1.1));
        gravel *= 1.0 - 0.25 * ruts * nearFade;
        albedo = mix(albedo, gravel, road);
        roughness = mix(roughness, 0.85, road);
    }

    // ---- Home airfield pavement (analytic, so it stays sharp at any distance) ----
    float pavedMask = 0.0;
    for (int i = 0; i < 8; ++i) {
        if (u.pavedInfo[i].y < 0.5) continue;
        vec2 d = abs(xz - u.paved[i].xy) - u.paved[i].zw;
        float inside = (1.0 - aaStep(0.0, d.x)) * (1.0 - aaStep(0.0, d.y));
        if (inside <= 0.0) continue;
        float kind = u.pavedInfo[i].x;
        vec3 pave;
        if (kind < 0.5) {
            // Runway: asphalt, joints, tire rubber and paint. North is -Z.
            float x = xz.x, n = -xz.y;
            float wear = texture(uNoise, vec2(x / 40.0, n / 260.0)).r;
            pave = vec3(0.060, 0.062, 0.065) * (0.82 + 0.40 * nFine.r) * (0.94 + 0.12 * wear);
            pave *= 1.0 - 0.3 * (1.0 - aaStep(0.06, abs(mod(n + 800.0, 28.0) - 14.0) - 13.94)) * nearFade; // transverse joints
            pave = mix(pave, vec3(0.085, 0.085, 0.082), smoothstep(0.55, 0.9, nMid.b) * 0.5);           // repaired patches
            float paint = 0.0;
            paint = max(paint, aaBand(20.3, 21.2, abs(x)));                                            // edge lines
            float dash = aaBand(0.0, 30.0, mod(n + 800.0 + 10.0, 50.0));
            paint = max(paint, (1.0 - aaStep(0.45, abs(x))) * dash * aaBand(-560.0, 560.0, n));         // center line
            paint = max(paint, runwayEndMarks(x, n + 800.0, 0, 1));                                    // "36" end (south)
            paint = max(paint, runwayEndMarks(-x, 800.0 - n, 2, 3));                                   // "18" end (north)
            vec3 paintCol = vec3(0.62, 0.62, 0.60) * (0.75 + 0.35 * nFine.g);
            pave = mix(pave, paintCol, paint * (0.80 + 0.2 * nMicro.b));
            // Dark tire streaks in the touchdown zones, leading over the numbers.
            float zone = max(smoothstep(-800.0, -700.0, n) * (1.0 - smoothstep(-420.0, -180.0, n)),
                             smoothstep(180.0, 420.0, n) * (1.0 - smoothstep(700.0, 800.0, n)));
            float lanes = exp(-sqr((abs(x) - 1.7) / 1.5)) + 0.28 * exp(-sqr(x / 5.5));
            float streak = texture(uNoise, vec2(x * 0.42, n / 150.0)).g * 0.65 + texture(uNoise, vec2(x * 1.7, n / 55.0)).a * 0.35;
            float rubber = saturate(zone * lanes * smoothstep(0.40, 0.72, streak));
            pave = mix(pave, vec3(0.020, 0.020, 0.022), rubber * 0.8);
            roughness = mix(0.82, 0.62, rubber);
        } else if (kind < 1.5) {
            // Taxiway: lighter asphalt with a yellow center line.
            pave = vec3(0.105, 0.105, 0.102) * (0.8 + 0.4 * nFine.r);
            vec2 rel2 = xz - u.paved[i].xy;
            float c = u.paved[i].z > u.paved[i].w ? abs(rel2.y) : abs(rel2.x);
            pave = mix(pave, vec3(0.62, 0.46, 0.05), (1.0 - aaStep(0.2, c)) * 0.8);
            roughness = 0.86;
        } else {
            // Apron: concrete slabs with joints and stains.
            pave = vec3(0.34, 0.335, 0.32) * (0.82 + 0.3 * nFine.g) * (0.92 + 0.16 * nMid.r);
            vec2 slab = abs(mod(xz, 6.0) - 3.0);
            float joint = 1.0 - aaStep(0.05, 2.97 - max(slab.x, slab.y));
            pave *= 1.0 - 0.45 * joint * nearFade;
            pave = mix(pave, pave * 0.45, smoothstep(0.62, 0.9, texture(uNoise, xz / 37.0).b) * 0.7);
            roughness = 0.8;
        }
        albedo = mix(albedo, pave, inside);
        pavedMask = max(pavedMask, inside);
    }
    // Worn shoulders next to the runway.
    {
        float sh = (1.0 - smoothstep(22.0, 30.0, abs(xz.x))) * (1.0 - smoothstep(800.0, 815.0, abs(xz.y))) * (1.0 - pavedMask);
        albedo = mix(albedo, vec3(0.26, 0.24, 0.16) * (0.8 + 0.4 * nFine.r), sh * 0.6);
    }

    // Scorch marks left by impacts.
    for (int i = 0; i < 24; ++i) {
        if (u.markInfo[i].z < 0.5 || u.markInfo[i].y > 0.5) continue;
        float r = u.marks[i].w;
        float d = length(xz - u.marks[i].xz) / r;
        if (d > 1.3) continue;
        float m = 1.0 - smoothstep(0.35, 1.0 + 0.3 * nFine.a, d);
        albedo = mix(albedo, vec3(0.016, 0.014, 0.012), m * 0.92);
    }

    Surface s;
    s.albedo = albedo;
    s.normal = N;
    s.roughness = roughness;
    s.metallic = 0.0;
    s.ao = contactOcclusion(world);
    s.emissive = vec3(0.0);
    float vis = sunVisibility(vRel, N);
    vec3 color = shadeSurface(s, vRel, vis, false);
#ifndef ENV_CAPTURE
    color = applyFog(color, vRel);
    color = applyClouds(color, gl_FragCoord.xy * u.viewport.zw, dist);
#else
    color = applyFog(color, vRel);
#endif
    outColor = vec4(color, 1.0);
}
