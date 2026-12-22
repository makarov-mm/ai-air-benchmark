// Elevation lookup and farmland layout shared by terrain, vegetation and water shaders.
#ifndef TERRAIN_COMMON_GLSL
#define TERRAIN_COMMON_GLSL

const vec2 FINE_ORIGIN = vec2(-12288.0, -15788.0);
const float FINE_CELL = 6.0;
const float FINE_CELLS = 4096.0;
const vec2 COARSE_ORIGIN = vec2(-49152.0, -52652.0);
const float COARSE_CELL = 48.0;
const float COARSE_CELLS = 2048.0;

vec2 fineUv(vec2 xz) { return ((xz - FINE_ORIGIN) / FINE_CELL + 0.5) / (FINE_CELLS + 1.0); }
vec2 coarseUv(vec2 xz) { return ((xz - COARSE_ORIGIN) / COARSE_CELL + 0.5) / (COARSE_CELLS + 1.0); }

/// Signed distances to the edges of all roads and of paved roads, positive inside. Meters, limited to eight.
vec2 roadDistances(FrameData f, vec2 eastNorth) {
    vec2 uv = (eastNorth - vec2(-2250.0, -2100.0)) / (vec2(1792.0, 4928.0) * 2.0);
    if (any(lessThan(uv, vec2(0.001))) || any(greaterThan(uv, vec2(0.999)))) return vec2(-8.0);
    return (TEX_LOD(f.textures.roadMap, LINEAR_CLAMP, uv, 0.0).rg - 0.5) * 16.0;
}

/// One inside the fine grid, zero outside, with a soft border.
float fineWeight(vec2 xz) {
    vec2 d = min(xz - FINE_ORIGIN, FINE_ORIGIN + FINE_CELL * FINE_CELLS - xz);
    return smoothstep(60.0, 420.0, min(d.x, d.y));
}

float terrainHeight(FrameData f, vec2 xz) {
    float w = fineWeight(xz);
    float h = 0.0;
    if (w > 0.0) h += w * TEX_LOD(f.textures.heightFine, LINEAR_CLAMP, fineUv(xz), 0.0).r;
    if (w < 1.0) h += (1.0 - w) * TEX_LOD(f.textures.heightCoarse, LINEAR_CLAMP, coarseUv(xz), 0.0).r;
    return h;
}

// Identical to bw::geo::FieldGrid. The first component counts parcels along the slope.
vec2 fieldGrid(vec2 eastNorth) {
    vec2 p = eastNorth;
    vec2 warp = vec2(0.24 * sin(p.y * 0.0033 + 1.3) + 0.10 * sin(p.x * 0.0061 + p.y * 0.0022),
                     0.22 * sin(p.x * 0.0037 + 0.4) + 0.12 * sin(p.y * 0.0053 - p.x * 0.0017 + 2.0));
    float c = cos(0.31), s = sin(0.31);
    return vec2((p.x * c + p.y * s) / 150.0, (-p.x * s + p.y * c) / 104.0) + warp;
}

#endif
