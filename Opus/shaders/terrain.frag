// Ground surfaces: beaches, meadows, farmland, forest floor, rock, roads and the airfield.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "terrain_common.glsl"
#include "lighting.glsl"
#include "airfield.glsl"

layout(push_constant, scalar) uniform Push { FrameData frame; } pc;
layout(location = 0) in vec3 inRelative;
layout(location = 0) out vec4 outColor;

// Layers of the ground texture arrays
const float GRASS = 0.0, MEADOW = 1.0, ROCK = 2.0, SAND = 3.0, SOIL = 4.0, CROP = 5.0, GRAVEL = 6.0, ASPHALT = 7.0, CONCRETE = 8.0, FOREST = 9.0;

struct Ground { vec3 albedo; float height; vec3 normal; float roughness; };

Ground unpackLayer(vec4 a, vec4 n) {
    Ground g;
    g.albedo = a.rgb;
    g.height = a.a;
    vec2 xy = n.xy * 2.0 - 1.0;
    g.normal = vec3(xy.x, sqrt(max(1.0 - dot(xy, xy), 0.0)), xy.y);
    g.roughness = n.z;
    return g;
}

/// The implicit variant needs neighboring pixels that take the same branch, or a weight that vanishes at its border.
Ground fetchLayer(FrameData f, vec2 p, float layer, float tile) {
    return unpackLayer(ARR(f.textures.groundAlbedo, ANISO_REPEAT, vec3(p / tile, layer)), ARR(f.textures.groundNormal, ANISO_REPEAT, vec3(p / tile, layer)));
}
/// `dx` and `dy` hold the screen space derivatives of `p`.
Ground fetchLayer(FrameData f, vec2 p, float layer, float tile, vec2 dx, vec2 dy) {
    return unpackLayer(ARR_GRAD(f.textures.groundAlbedo, ANISO_REPEAT, vec3(p / tile, layer), dx / tile, dy / tile),
                       ARR_GRAD(f.textures.groundNormal, ANISO_REPEAT, vec3(p / tile, layer), dx / tile, dy / tile));
}

/// Faces of rock break up at two similar scales, so that no single network of cracks stands out.
Ground sampleRock(FrameData f, vec2 p) {
    Ground a = fetchLayer(f, p, ROCK, 13.0), b = fetchLayer(f, vec2(p.x * 0.96 - p.y * 0.28, p.x * 0.28 + p.y * 0.96), ROCK, 37.0);
    a.albedo *= 0.50 + 0.95 * b.height;
    a.normal = normalize(vec3(a.normal.x + b.normal.x * 0.8, a.normal.y, a.normal.z + b.normal.z * 0.8));
    return a;
}

vec2 turned(vec2 p) { return vec2(p.x * 0.8 - p.y * 0.6, p.x * 0.6 + p.y * 0.8); }

/// Combines two scales of the same material so that the repetition disappears.
Ground combineScales(Ground a, Ground b) {
    a.albedo = a.albedo * (0.45 + 1.1 * b.height) * 0.62 + b.albedo * 0.38;
    a.normal = normalize(vec3(a.normal.x + b.normal.x * 0.22, a.normal.y, a.normal.z + b.normal.z * 0.22));
    return a;
}

Ground sampleLayer(FrameData f, vec2 p, float layer, float tile) {
    return combineScales(fetchLayer(f, p, layer, tile), fetchLayer(f, turned(p), layer, tile * 7.3));
}
Ground sampleLayer(FrameData f, vec2 p, float layer, float tile, vec2 dx, vec2 dy) {
    return combineScales(fetchLayer(f, p, layer, tile, dx, dy), fetchLayer(f, turned(p), layer, tile * 7.3, turned(dx), turned(dy)));
}

/// Paving is fine-grained. Only its tone varies at the larger scale.
Ground samplePaving(FrameData f, vec2 p, float layer, float tile, float relief) {
    Ground a = fetchLayer(f, p, layer, tile);
    float tone = fetchLayer(f, turned(p), layer, tile * 9.1).height;
    a.albedo *= 0.72 + 0.56 * tone;
    a.normal = normalize(vec3(a.normal.x * relief, a.normal.y, a.normal.z * relief));
    return a;
}

/// Crop rows stay fine-grained. Tone varies in broad irregular patches and along the tracks of farm machines.
Ground sampleField(FrameData f, mat2 turn, vec2 p, float layer, float tile, vec2 dx, vec2 dy) {
    vec2 rows = turn * p;
    dx = turn * dx;
    dy = turn * dy;
    Ground a = fetchLayer(f, rows, layer, tile, dx, dy);
    float patches = ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(p / 53.0, GRASS)).a * 0.6 + ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(p.yx / 19.0, MEADOW)).a * 0.4;
    float track = abs(mod(rows.y, 13.0) - 6.5);
    float width = max(length(abs(dx) + abs(dy)), 0.05);
    track = saturate(0.5 - (min(track, abs(track - 1.7)) - 0.22) / width) * saturate(0.44 / width);
    a.albedo *= (0.74 + 0.56 * patches) * (1.0 - 0.38 * track);
    a.normal = normalize(vec3(a.normal.x * 0.8, a.normal.y, a.normal.z * 0.8));
    return a;
}

void blend(inout Ground g, Ground other, float weight) {
    // Height-aware transition keeps grains and tufts intact along the border.
    float w = saturate((weight - 0.5) * 2.2 + 0.5 + (other.height - g.height) * 0.8 * (1.0 - abs(weight * 2.0 - 1.0)));
    w = weight <= 0.0 ? 0.0 : (weight >= 1.0 ? 1.0 : w);
    g.albedo = mix(g.albedo, other.albedo, w);
    g.height = mix(g.height, other.height, w);
    g.normal = normalize(mix(g.normal, other.normal, w));
    g.roughness = mix(g.roughness, other.roughness, w);
}

void main() {
    FrameData f = pc.frame;
    vec3 world = f.camera + inRelative;
    vec2 p = vec2(world.x, -world.z);       // East, north
    float viewDistance = length(inRelative);
    float w = fineWeight(world.xz);

    vec2 nf = TEX(f.textures.normalFine, ANISO_CLAMP, terrainUv(world.xz)).xy;
    vec2 nc = TEX(f.textures.normalCoarse, ANISO_CLAMP, (world.xz - COARSE_ORIGIN) / (COARSE_CELL * COARSE_CELLS)).xy;
    vec2 nxz = mix(nc, nf, w);
    vec3 macro = normalize(vec3(nxz.x, sqrt(max(1.0 - dot(nxz, nxz), 0.02)), nxz.y));
    vec4 surface = mix(TEX(f.textures.surfaceCoarse, LINEAR_CLAMP, (world.xz - COARSE_ORIGIN) / (COARSE_CELL * COARSE_CELLS)),
                       TEX(f.textures.surfaceFine, LINEAR_CLAMP, terrainUv(world.xz)), w);
    float slope = 1.0 - macro.y;
    float h = world.y;

    vec2 dx = dFdx(p), dy = dFdy(p);

    // Large irregular variation, soft noise at three wide scales
    float v0 = ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(p / 1900.0, MEADOW)).a;
    float v1 = ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(p.yx / 430.0, GRASS)).a;
    float v2 = ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(p / 97.0, MEADOW)).a;
    float variation = saturate((v0 * 0.35 + v1 * 0.30 + v2 * 0.35 - 0.5) * 2.0 + 0.5);

    Ground g = sampleLayer(f, p, GRASS, 5.5);
    g.albedo *= mix(vec3(0.74, 0.88, 0.70), vec3(1.34, 1.16, 1.00), variation);
    blend(g, sampleLayer(f, p, MEADOW, 7.0), smoothstep(0.47, 0.60, v1 * 0.6 + v0 * 0.4 + h * 0.0006));

    // Farmland parcels with their own crop, row direction and hue
    if (surface.g > 0.02) {
        vec2 grid = fieldGrid(p), cell = floor(grid), local = fract(grid);
        uint id = hash(uvec2(ivec2(cell) + 4096));
        float kind = unit(id), tint = unit(hash(id + 5u));
        vec2 inset = min(local, 1.0 - local) * vec2(150.0, 104.0);
        float inside = smoothstep(1.2, 3.2, min(inset.x, inset.y)) * smoothstep(0.35, 0.62, surface.g);
        float angle = 0.31 + (kind > 0.5 ? 1.5708 : 0.0);
        mat2 turn = mat2(cos(angle), -sin(angle), sin(angle), cos(angle));
        Ground crop;
        if (kind < 0.30) {
            crop = sampleField(f, turn, p, CROP, 6.0, dx, dy);
            crop.albedo *= mix(vec3(1.15, 0.94, 0.52), vec3(1.02, 0.96, 0.66), tint);
        } else if (kind < 0.48) {
            crop = sampleField(f, turn, p, SOIL, 6.0, dx, dy);
            crop.albedo *= mix(0.8, 1.15, tint);
        } else if (kind < 0.74) {
            crop = sampleField(f, turn, p, CROP, 5.0, dx, dy);
            crop.albedo *= mix(vec3(0.34, 0.56, 0.22), vec3(0.50, 0.66, 0.28), tint);
        } else {
            crop = sampleLayer(f, p, MEADOW, 6.0, dx, dy);
            crop.albedo *= mix(vec3(0.82, 0.98, 0.62), vec3(1.05, 1.06, 0.74), tint);
        }
        crop.albedo *= 0.86 + 0.28 * v2;
        blend(g, crop, inside);
    }

    blend(g, sampleLayer(f, p, FOREST, 6.0), smoothstep(0.25, 0.85, surface.r + (v2 - 0.5) * 0.5) * 0.85);
    g.albedo *= mix(vec3(1.0), vec3(0.92, 1.02, 0.80), smoothstep(0.3, 0.9, surface.r));
    float paveMask = 0.0;
    // Gardens and yards of the village, packed ground on the quays
    if (surface.a > 0.05) {
        float quay = step(p.x, -1200.0) * step(p.y, 3400.0);
        float lots = ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(p / 58.0, SOIL)).a * 0.6 + ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(p.yx / 140.0, GRASS)).a * 0.4;
        float yard = smoothstep(0.47, 0.66, lots) * smoothstep(0.35, 0.85, surface.a) * 0.62;
        Ground packed = sampleLayer(f, p, GRAVEL, 4.5);
        packed.albedo *= mix(vec3(0.92, 0.84, 0.70), vec3(0.50, 0.48, 0.44), quay);
        blend(g, packed, mix(yard, smoothstep(0.35, 0.6, surface.a), quay));
        Ground slabs = samplePaving(f, p, CONCRETE, 5.0, 0.6);
        slabs.albedo *= 0.82;
        blend(g, slabs, quay * smoothstep(0.35, 0.6, surface.a) * smoothstep(-1862.0, -1850.0, p.x + (v2 - 0.4) * 14.0));
        paveMask = quay * smoothstep(0.35, 0.6, surface.a);
    }

    // Rock on steep ground, sand along the waterline
    float rocky = smoothstep(0.17, 0.30, slope + (v2 - 0.5) * 0.10);
    // Outcrops and scree on the high ridge
    float outcrop = smoothstep(0.53, 0.63, v2 * 0.62 + v1 * 0.38 + slope * 0.50) * smoothstep(150.0, 330.0, h) * 0.9;
    rocky = max(rocky, outcrop);
    // Rubble of the harbor breakwaters
    if (p.x > -1782.0 && p.x < -1090.0 && p.y > 2050.0 && p.y < 3070.0) rocky = 1.0;
    // Boulders and sea stacks below East Head
    rocky = max(rocky, smoothstep(520.0, 440.0, length(p - vec2(1150.0, 1450.0))) * smoothstep(17.0, 10.0, h + (v2 - 0.5) * 6.0));
    if (rocky > 0.0) {
        // Two vertical projections share the walls that face neither axis.
        float side = smoothstep(0.36, 0.64, abs(macro.x) / max(abs(macro.x) + abs(macro.z), 1e-4));
        Ground cliff = sampleRock(f, vec2(side < 0.5 ? world.x : world.z, world.y * 1.4));
        if (side > 0.0 && side < 1.0) blend(cliff, sampleRock(f, vec2(side < 0.5 ? world.z : world.x, world.y * 1.4)), min(side, 1.0 - side));
        cliff.albedo *= mix(vec3(0.86, 0.84, 0.82), vec3(1.12, 1.05, 0.96), v1);
        // Tilted strata of different tone, water stains down the face and lichen on the ledges
        float along = world.x * 0.8 - world.z * 0.6, layer_ = h + along * 0.055 + (v2 - 0.5) * 9.0;
        float strata = ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(layer_ / 47.0, along / 760.0, GRASS)).a;
        float thin = ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(layer_ / 13.0, along / 410.0, MEADOW)).a;
        float stains = ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(along / 38.0, h / 260.0, SOIL)).a;
        cliff.albedo *= mix(vec3(0.60, 0.62, 0.66), vec3(1.26, 1.14, 0.98), smoothstep(0.32, 0.66, strata * 0.62 + thin * 0.38));
        cliff.albedo *= mix(1.0, 0.66, smoothstep(0.50, 0.72, stains) * smoothstep(0.88, 0.62, macro.y));
        float ledge = smoothstep(0.58, 0.76, macro.y + (v2 - 0.5) * 0.24 + (cliff.height - 0.5) * 0.30) * smoothstep(9.0, 19.0, h + (v2 - 0.5) * 8.0);
        cliff.albedo = mix(cliff.albedo, g.albedo * vec3(0.92, 0.96, 0.80), ledge * 0.85 * (1.0 - outcrop));
        // Wet stone with a dark band of algae above the reach of the surf
        float tide = h + (v2 - 0.5) * 3.0;
        cliff.albedo *= mix(vec3(1.0), vec3(0.34, 0.36, 0.31), smoothstep(5.4, 2.2, tide));
        cliff.roughness = mix(cliff.roughness, 0.34, smoothstep(3.2, 1.2, tide));
        blend(g, cliff, rocky);
    }
    float beach = smoothstep(2.7 + (v2 - 0.5) * 2.2, 1.5, h) * (1.0 - rocky) * (1.0 - paveMask);
    if (beach > 0.0) {
        Ground sand = sampleLayer(f, p, SAND, 6.5);
        float wet = smoothstep(1.05, 0.15, h);
        sand.albedo *= mix(1.0, 0.52, wet);
        sand.roughness = mix(sand.roughness, 0.36, wet);
        blend(g, sand, beach);
    }

    vec2 roads = roadDistances(f, p);
    if (roads.x > -7.9) {
        float pixel = max(length(fwidth(p)) * 0.7, 0.05);
        // Grass strip between the wheel ruts of unpaved tracks
        float ruts = smoothstep(0.2, 0.9, abs(roads.x - 1.15) + 0.5 * (v2 - 0.4));
        Ground track = sampleLayer(f, p, GRAVEL, 4.0);
        track.albedo *= vec3(1.05, 0.96, 0.82);
        blend(g, track, saturate(roads.x / max(pixel, 0.55) + 0.5) * mix(1.0, 0.45, ruts * step(roads.y, -7.9) * smoothstep(3.0, 0.5, pixel)));
        if (roads.y > -1.0 - 2.0 * pixel) {
            Ground paved = samplePaving(f, p, ASPHALT, 2.8, 0.5);
            paved.albedo *= vec3(1.10, 1.06, 1.0);
            blend(g, paved, saturate((roads.y - 0.35) / max(pixel, 0.12) + 0.5));
        }
    }

    if (abs(p.x + 90.0) < 260.0 && abs(p.y) < 860.0 && f.simple == 0u) {
        float pixel = max(length(fwidth(p)) * 0.7, 0.02);
        Pavement pave = pavementAt(p, pixel);
        // Mown and worn grass close to the pavement
        float worn = smoothstep(9.0, 0.0, pave.edge + (v2 - 0.4) * 7.0);
        // The branches reach beyond the visible edges so that texture derivatives stay valid there.
        if (pave.edge > -3.0 * pixel) blend(g, sampleLayer(f, p, GRAVEL, 3.5), worn * 0.62);
        if (pave.asphaltEdge < 3.0 * pixel) {
            Ground a = samplePaving(f, p, ASPHALT, 2.6, 0.45);
            bool strip = abs(p.x) <= RUNWAY_HALF.x + 1.0;
            // Construction joints, patches and sun-bleached lanes
            float joint = min(abs(mod(p.x + 3.67, 7.33) - 3.67), abs(mod(p.y, 45.0) - 22.5));
            a.albedo *= 1.0 - 0.32 * smoothstep(0.10 + pixel * 0.5, 0.0, joint) * saturate(0.4 / pixel);
            uint patchId = hash(uvec2(ivec2(floor(vec2(p.x + 25.67, p.y) / vec2(7.33, 45.0))) + 512));
            a.albedo *= 0.90 + 0.20 * unit(patchId);
            if (strip) {
                float paint = runwayPaint(p, pixel);
                float chipped = smoothstep(0.18, 0.42, a.height + 0.25 * (v2 - 0.3));
                float rubber = tireStreaks(p, f);
                a.albedo = mix(a.albedo, vec3(0.66, 0.65, 0.61), paint * chipped * 0.9);
                a.albedo *= 1.0 - 0.80 * rubber;
                a.roughness = mix(a.roughness, 0.62, paint * 0.5);
                a.normal = normalize(mix(a.normal, vec3(0.0, 1.0, 0.0), max(paint, rubber) * 0.6));
                a.roughness = mix(a.roughness, 0.55, rubber * 0.6);
            } else {
                float line = saturate(0.5 - (abs(p.x + 78.0) - 0.12) / pixel) * step(abs(p.y + 90.0), 640.0);
                a.albedo = mix(a.albedo, vec3(0.62, 0.44, 0.07), line * 0.8);
            }
            blend(g, a, pave.asphalt);
        }
        if (pave.concreteEdge < 3.0 * pixel) {
            Ground c = samplePaving(f, p, CONCRETE, 5.0, 0.6);
            vec2 slab = abs(mod(p, vec2(7.5)) - 3.75);
            float joint = 3.75 - max(slab.x, slab.y);
            c.albedo *= 1.0 - 0.45 * smoothstep(0.05 + pixel * 0.5, 0.0, joint) * saturate(0.3 / pixel);
            c.albedo *= 0.88 + 0.22 * unit(hash(uvec2(ivec2(floor(p / 7.5)) + 512)));
            float oil = smoothstep(0.56, 0.80, ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(p / 47.0, GRASS)).a * 0.6 + v2 * 0.4);
            c.albedo *= 1.0 - 0.4 * oil;
            blend(g, c, pave.concrete);
        }
    }

    // Drainage ditches with lush banks and shallow water along the bottom
    if (abs(p.x - 84.0) < 34.0 && p.y > -950.0 && p.y < 1140.0 && h > 3.0) {
        float pixel = max(length(fwidth(p)) * 0.7, 0.03);
        float ditch = ditchDistance(p + vec2(0.7, 0.4) * sin(p.yx * 0.11 + v1 * 9.0));
        Ground bank = sampleLayer(f, p, GRASS, 4.0);
        bank.albedo *= vec3(0.62, 0.90, 0.52);
        blend(g, bank, smoothstep(7.5, 2.5, ditch + (v2 - 0.5) * 5.0) * 0.92);
        Ground mud = sampleLayer(f, p, SOIL, 3.0);
        mud.albedo *= 0.62;
        blend(g, mud, saturate((1.15 + (v2 - 0.5) * 1.2 - ditch) / max(pixel, 0.35) + 0.5));
        float water = saturate((0.72 + (v1 - 0.5) * 1.3 - ditch) / max(pixel, 0.10) + 0.5) * smoothstep(3.0, 9.0, h);
        g.albedo = mix(g.albedo, vec3(0.022, 0.028, 0.020), water);
        g.normal = normalize(mix(g.normal, vec3(0.0, 1.0, 0.0), water));
        g.roughness = mix(g.roughness, 0.10, water);
        macro = normalize(mix(macro, vec3(0.0, 1.0, 0.0), water));
    }

    // Burned ground after impacts
    for (uint i = 0u; i < f.scorchCount; ++i) {
        float d = length(world.xz - f.scorch[i].center) / f.scorch[i].radius;
        if (d > 1.3) continue;
        float burn = smoothstep(1.15, 0.25, d + (v2 - 0.5) * 0.9 + (g.height - 0.5) * 0.4) * f.scorch[i].strength;
        g.albedo = mix(g.albedo, vec3(0.018, 0.016, 0.014), burn * 0.92);
        g.roughness = mix(g.roughness, 0.9, burn);
    }

    float detailFade = smoothstep(900.0, 250.0, viewDistance);
    vec3 tangent = normalize(vec3(macro.y, -macro.x, 0.0)), bitangent = cross(tangent, macro);
    vec3 detail = mix(vec3(0.0, 1.0, 0.0), g.normal, 0.35 + 0.65 * detailFade);
    Surface s;
    s.albedo = g.albedo;
    s.metallic = 0.0;
    s.normal = normalize(tangent * detail.x + macro * detail.y - bitangent * detail.z);
    s.geometricNormal = macro;
    s.roughness = clamp(g.roughness, 0.10, 1.0);
    s.occlusion = mix(1.0, 0.55 + 0.6 * g.height, 0.6) * (1.0 - 0.18 * smoothstep(0.35, 0.9, surface.r));
    s.emission = vec3(0.0);
    s.translucency = 0.0;

    // Ambient contact shadow below the wheels and the fuselage of the parked aircraft
    float contact = 1.0;
    for (int i = 0; i < 3; ++i) {
        vec3 d = inRelative - f.wheels[i].xyz;
        float r = f.wheels[i].w;
        if (r <= 0.0) continue;
        contact *= 1.0 - 0.85 * exp(-dot(d, d) / square(r * 0.95));
        contact *= 1.0 - 0.30 * exp(-dot(d, d) / square(r * 4.0));
    }
    s.occlusion *= contact;
    vec3 color = shadeSurface(f, s, inRelative, contact);
    outColor = vec4(applyHaze(f, color, inRelative), 1.0);
}
