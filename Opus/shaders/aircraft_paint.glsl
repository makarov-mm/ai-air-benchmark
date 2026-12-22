// Procedural paint schemes, markings, panel seams, rivets and wear of the three aircraft designs.
// Everything is evaluated in body coordinates while the textures are baked.
#ifndef AIRCRAFT_PAINT_GLSL
#define AIRCRAFT_PAINT_GLSL

#include "noise.glsl"

const uint KESTREL = 0, VIPER = 1, MANTA = 2;

struct PaintInput {
    uint type, finish, layout_;
    vec3 position, normal;
    vec2 panel;             // Unrolled surface coordinates in meters
    float texel;            // Size of one texel in meters
};
struct Paint { vec3 albedo; float metallic; float roughness; float occlusion; };

const vec3 ALUMINUM = vec3(0.790, 0.800, 0.810);
const vec3 NAVY = vec3(0.012, 0.026, 0.074);
const vec3 YELLOW = vec3(0.760, 0.420, 0.018);
const vec3 RED = vec3(0.480, 0.024, 0.018);
const vec3 WHITE = vec3(0.780, 0.775, 0.740);
const vec3 ORANGE = vec3(0.740, 0.170, 0.016);
const vec3 OLIVE = vec3(0.058, 0.064, 0.030);
const vec3 PALE_GRAY = vec3(0.390, 0.410, 0.405);
const vec3 DARK_BORDER = vec3(0.020, 0.018, 0.016);

float noise3(vec3 p, uint seed) { return tiledNoise3(p + 512.0, 1024u, seed); }
float fbm3(vec3 p, uint seed) { return noise3(p, seed) * 0.55 + noise3(p * 2.03, seed + 1u) * 0.28 + noise3(p * 4.11, seed + 2u) * 0.17; }
/// Coverage of a region from its signed distance, softened to one texel.
float cover(float distance_, float texel) { return saturate(0.5 - distance_ / max(texel, 1e-5)); }

struct Seams { float line; float rivet; uint id; float weight; };

float rivetRow(float across, float along, float spacing) { return length(vec2(across, mod(along, spacing) - spacing * 0.5)); }

/// Rectangular skin panels with rivets along every seam. Lengths are meters.
Seams seamGrid(vec2 q, vec2 size, float stagger, uint seed) {
    Seams s;
    q += 64.0 * size;
    float row = floor(q.x / size.x), x = q.x - row * size.x;
    float shift = unit(hash(uvec2(uint(row), seed))) * stagger;
    float column = floor((q.y + shift) / size.y), y = q.y + shift - column * size.y;
    vec2 d = min(vec2(x, y), size - vec2(x, y));
    s.line = min(d.x, d.y);
    s.id = hash(uvec3(uint(row), uint(column), seed));
    // Some long panels span two rows.
    s.rivet = min(rivetRow(d.x - 0.020, q.y, 0.040), rivetRow(d.y - 0.020, q.x, 0.040));
    // Fainter lines of flush fasteners above stringers
    float stringer = abs(mod(y, size.y / 3.0) - size.y / 6.0);
    s.weight = 1.0;
    float inner = rivetRow(stringer, q.x, 0.055);
    if (inner < s.rivet) {
        s.rivet = inner;
        s.weight = 0.45;
    }
    return s;
}

Seams seamsAt(PaintInput p) {
    if (p.layout_ == LAYOUT_FUSELAGE) return seamGrid(p.panel, vec2(p.type == MANTA ? 0.88 : 0.66, 0.47), 0.30, 3u);
    if (p.layout_ == LAYOUT_COWLING) return seamGrid(p.panel, vec2(0.92, 0.58), 0.0, 5u);
    if (p.layout_ == LAYOUT_NACELLE) return seamGrid(p.panel, vec2(0.74, 0.52), 0.2, 7u);
    if (p.layout_ == LAYOUT_WING) return seamGrid(p.panel, vec2(p.type == MANTA ? 0.95 : 0.74, 0.44), 0.16, p.normal.y > 0.0 ? 11u : 13u);
    if (p.layout_ == LAYOUT_TAIL || p.layout_ == LAYOUT_FIN) return seamGrid(p.panel, vec2(0.52, 0.42), 0.1, 17u);
    Seams none;
    none.line = 1.0;
    none.rivet = 1.0;
    none.id = 0u;
    none.weight = 0.0;
    return none;
}

/// Signed distance to a rounded rectangle.
float plate(vec2 p, vec2 center, vec2 half_, float corner) {
    vec2 d = abs(p - center) - half_ + corner;
    return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - corner;
}

/// Access hatches: distance to the closest outline.
float hatchAt(PaintInput p) {
    float d = 1.0;
    if (p.layout_ == LAYOUT_FUSELAGE) {
        vec2 q = vec2(p.position.z, p.position.y);
        d = min(d, plate(q, vec2(1.62, -0.10), vec2(0.21, 0.15), 0.05));
        d = min(d, plate(q, vec2(2.72, 0.02), vec2(0.13, 0.11), 0.11));
        d = min(d, plate(q, vec2(-0.72, 0.10), vec2(0.17, 0.12), 0.03));
        d = min(d, plate(q, vec2(4.62, 0.26), vec2(0.13, 0.055), 0.03));
    } else if (p.layout_ == LAYOUT_WING) {
        vec2 q = vec2(abs(p.position.x), p.position.z);
        if (p.normal.y > 0.0) {
            d = min(d, plate(q, vec2(2.77, -0.20), vec2(0.32, 0.23), 0.04));     // Ammunition bay
            d = min(d, plate(q, vec2(1.62, 0.18), vec2(0.17, 0.12), 0.12));      // Fuel filler panel
            d = min(d, plate(q, vec2(4.25, 0.10), vec2(0.14, 0.09), 0.03));
        } else {
            d = min(d, plate(q, vec2(2.35, 0.30), vec2(0.16, 0.11), 0.03));
            d = min(d, plate(q, vec2(3.95, 0.24), vec2(0.13, 0.10), 0.10));
        }
    }
    return d;
}

/// Height of seams and fasteners in meters.
float reliefAt(PaintInput p) {
    Seams s = seamsAt(p);
    float width = max(0.0022, p.texel * 0.75);
    float h = -0.0011 * smoothstep(width, width * 0.35, s.line) * min(0.0030 / width, 1.0);
    float radius = max(0.0062, p.texel * 0.9);
    h += 0.0008 * s.weight * smoothstep(radius, radius * 0.4, s.rivet) * min(0.0062 / radius, 1.0);
    float hatch = hatchAt(p);
    h -= 0.0010 * smoothstep(width, width * 0.35, abs(hatch));
    return h;
}

/// Compass star: four long points and four short diagonal ones, unit radius.
float compassStar(vec2 p) {
    p = abs(p);
    if (p.x > p.y) p = p.yx;
    float main_ = p.x / 0.20 + p.y / 0.94 - 1.0;
    vec2 r = abs(vec2(p.x - p.y, p.x + p.y)) * 0.70710678;
    if (r.x > r.y) r = r.yx;
    float diagonal = r.x / 0.135 + r.y / 0.56 - 1.0;
    return min(main_ * 0.19, diagonal * 0.13);
}

/// Emblem of the patrol: a white compass star in a navy circle.
void compassEmblem(inout Paint o, vec2 q, float radius, float texel) {
    float r = length(q);
    if (r > radius * 1.3) return;
    float ring = cover(r - radius * 1.10, texel), disk = cover(r - radius, texel), star = cover(compassStar(q / radius) * radius, texel);
    vec3 color = mix(WHITE, NAVY * 1.15, disk);
    color = mix(color, WHITE, star);
    o.albedo = mix(o.albedo, color, ring);
    o.metallic *= 1.0 - ring;
    o.roughness = mix(o.roughness, 0.42, ring);
}

/// Emblem of the raiders: an orange diamond with a narrow dark border.
void diamondEmblem(inout Paint o, vec2 q, float radius, float texel) {
    float d = (abs(q.x) + abs(q.y) * 0.82 - radius) * 0.77;
    float border = cover(d - radius * 0.115, texel), core = cover(d, texel);
    o.albedo = mix(o.albedo, mix(DARK_BORDER, ORANGE * 1.05, core), border);
    o.roughness = mix(o.roughness, 0.45, border);
}

float strokeSegment(vec2 p, vec2 a, vec2 b) {
    vec2 q = p - a, d = b - a;
    return length(q - d * saturate(dot(q, d) / dot(d, d)));
}
/// The aircraft number 07 in a cell of width 1.7 and height 1.4, origin at the center.
float numberDistance(vec2 p) {
    vec2 z = abs(p - vec2(-0.46, 0.0)) - vec2(0.12, 0.40);
    float zero = abs(length(max(z, 0.0)) + min(max(z.x, z.y), 0.0) - 0.20);
    float seven = min(strokeSegment(p, vec2(0.16, 0.60), vec2(0.80, 0.60)), strokeSegment(p, vec2(0.80, 0.60), vec2(0.36, -0.60)));
    return min(zero, seven) - 0.105;
}

/// Small stencil lines that suggest maintenance instructions.
float stencil(vec2 q, vec2 origin, float rows, float texel) {
    vec2 p = (q - origin) / 0.0135;
    if (p.x < 0.0 || p.y < 0.0 || p.x > 26.0 || p.y > rows * 2.0) return 0.0;
    vec2 cell = floor(p / vec2(0.62, 2.0));
    float letter = step(0.34, unit(hash(uvec3(uvec2(cell), 91u)))) * step(fract(p.y * 0.5), 0.55) * step(fract(p.x / 0.62), 0.8);
    return letter * saturate(0.012 / texel);
}

Paint paintSkin(PaintInput p) {
    vec3 q = p.position;
    float side = q.x < 0.0 ? -1.0 : 1.0, up = p.normal.y;
    Paint o;
    o.occlusion = 1.0;
    bool wing = p.layout_ == LAYOUT_WING, fin = p.layout_ == LAYOUT_FIN, tail = p.layout_ == LAYOUT_TAIL;
    bool hull = !wing && !fin && !tail;
    Seams seams = seamsAt(p);
    float tone = unit(seams.id), tone2 = unit(hash(seams.id + 3u));
    float grime = fbm3(q * 3.1, 31u) * 0.5 + 0.5, fine = fbm3(q * 17.0, 37u) * 0.5 + 0.5;
    float painted = 1.0;    // 0 where the bare metal shows

    if (p.type == KESTREL) {
        // Clear-lacquered sheets keep part of the diffuse light, which reads as silver under a blue sky.
        o.albedo = vec3(0.875, 0.850, 0.805) * mix(0.93, 1.03, tone);
        o.metallic = 0.76;
        // Rolling direction and slightly different sheets give every panel its own sheen.
        float brushed = noise3(vec3(p.panel * vec2(9.0, 240.0), 1.0), 41u);
        o.roughness = 0.345 + 0.075 * tone2 + 0.035 * brushed + 0.07 * (grime - 0.5);
        painted = 0.0;
        float navy = 0.0;
        if (hull) {
            float boundary = mix(0.285, -0.17, smoothstep(0.95, 2.35, q.z)) + 0.05 * smoothstep(3.0, 5.0, q.z);
            navy = cover(boundary - q.y, p.texel * 1.5);
            if (p.layout_ == LAYOUT_COWLING) {
                float front = cover(q.z + 1.90, p.texel);
                o.albedo = mix(o.albedo, YELLOW * mix(0.9, 1.08, grime), front);
                navy *= 1.0 - front;
                o.metallic *= 1.0 - front;
                o.roughness = mix(o.roughness, 0.36, front);
                painted = max(painted, front);
            }
            // Red band around the rear fuselage with thin white edges
        } else if (wing) {
            navy = cover(4.62 + 0.10 * q.z - abs(q.x), p.texel);
            float edge = cover(abs(abs(q.x) - 4.60 - 0.10 * q.z) - 0.022, p.texel);
            o.albedo = mix(o.albedo, YELLOW, edge);
            o.metallic *= 1.0 - edge;
            painted = max(painted, edge);
        }
        o.albedo = mix(o.albedo, NAVY * mix(0.85, 1.25, tone * 0.5 + grime * 0.5), navy);
        o.metallic *= 1.0 - navy;
        o.roughness = mix(o.roughness, 0.36 + 0.12 * grime, navy);
        painted = max(painted, navy);
        float band = 0.0, edges = 0.0;
        if (hull) {
            band = cover(abs(q.z - 3.86) - 0.21, p.texel);
            edges = cover(abs(abs(q.z - 3.86) - 0.235) - 0.022, p.texel);
        } else if (fin) {
            band = cover(abs(q.y - 1.36) - 0.15, p.texel);
            edges = cover(abs(abs(q.y - 1.36) - 0.170) - 0.018, p.texel);
        }
        o.albedo = mix(mix(o.albedo, RED * mix(0.9, 1.15, grime), band), WHITE, edges);
        o.metallic *= 1.0 - max(band, edges);
        o.roughness = mix(o.roughness, 0.40, max(band, edges));
        painted = max(painted, max(band, edges));
        if (wing) compassEmblem(o, vec2(abs(q.x) - 3.72, q.z - 0.13), 0.50, p.texel);
        if (hull && q.z > 0.5) {
            // The number reads from left to right on both sides of the fuselage.
            compassEmblem(o, vec2(q.z - 2.12, q.y - 0.14), 0.235, p.texel);
            float number = cover(numberDistance(vec2((2.98 - q.z) * side, q.y - 0.17) / 0.27) * 0.27, p.texel);
            o.albedo = mix(o.albedo, WHITE, number);
            o.roughness = mix(o.roughness, 0.45, number);
        }
        if (wing && up > 0.0) {
            // Rough black walkway beside the cockpit
            float walk = cover(plate(vec2(abs(q.x), q.z), vec2(0.80, 0.22), vec2(0.13, 0.78), 0.03), p.texel) * smoothstep(0.25, 0.45, fine + 0.12);
            o.albedo = mix(o.albedo, vec3(0.045), walk);
            o.metallic *= 1.0 - walk;
            o.roughness = mix(o.roughness, 0.88, walk);
        }
    } else {
        float edgeNoise = fbm3(q * 1.7, 43u) * 0.10;
        float below;
        if (hull) below = cover(q.y + (p.type == MANTA ? 0.10 : 0.13) + edgeNoise, 0.05);
        else if (fin) below = 0.0;
        else below = up < 0.0 ? 1.0 : 0.0;
        if (p.type == VIPER) {
            vec3 top = OLIVE * mix(0.84, 1.22, grime);
            top = mix(top, vec3(0.034, 0.042, 0.026), smoothstep(0.02, 0.16, fbm3(q * 0.85 + 3.0, 47u)) * 0.75);
            o.albedo = mix(top, PALE_GRAY * mix(0.88, 1.08, grime), below);
        } else {
            float pattern = fbm3(q * vec3(0.34, 0.5, 0.42) + 9.0, 53u);
            vec3 top = mix(vec3(0.078, 0.112, 0.142), vec3(0.150, 0.186, 0.208), smoothstep(-0.03, 0.03, pattern + 0.02 * fine));
            top = mix(top, vec3(0.050, 0.074, 0.098), smoothstep(0.13, 0.18, pattern));
            o.albedo = mix(top * mix(0.9, 1.12, grime), vec3(0.300, 0.340, 0.365) * mix(0.9, 1.06, grime), below);
        }
        o.albedo *= mix(0.94, 1.05, tone);
        o.metallic = 0.0;
        o.roughness = 0.52 + 0.14 * (grime - 0.5) + 0.05 * tone2;
        if (p.type == VIPER) {
            if (hull) {
                float nose = cover(q.z + 1.83 + 0.10 * (q.y - 0.02), p.texel);
                o.albedo = mix(o.albedo, ORANGE * mix(0.92, 1.08, grime), nose);
                o.roughness = mix(o.roughness, 0.42, nose);
            }
            if (hull || fin) {
                float f = q.z - 0.62 * (q.y - 0.1);
                float stripes = max(cover(abs(f - 3.42) - 0.135, p.texel), cover(abs(f - 3.92) - 0.135, p.texel));
                if (fin) stripes *= cover(q.y - 0.62, p.texel);
                o.albedo = mix(o.albedo, WHITE, stripes * step(2.0, q.z));
            }
            if (wing) diamondEmblem(o, vec2(abs(q.x) - 3.72, q.z - 0.14), 0.52, p.texel);
            if (hull) diamondEmblem(o, vec2(q.z - 2.18, q.y - 0.12) * vec2(1.0, 0.82), 0.25, p.texel);
        } else {
            if (wing) diamondEmblem(o, vec2(abs(q.x) - 6.55, q.z - 0.10), 0.80, p.texel);
            if (hull && abs(q.x) < 1.2) diamondEmblem(o, vec2(q.z - 3.75, q.y - 0.28) * vec2(1.0, 0.82), 0.40, p.texel);
            if (fin) {
                float f = (q.z - 7.72) - abs(q.y - 1.16) * 0.80;
                float chevron = max(cover(abs(f - 0.14) - 0.085, p.texel), cover(abs(f - 0.46) - 0.085, p.texel));
                o.albedo = mix(o.albedo, WHITE, chevron * step(0.35, q.y) * step(q.y, 1.92));
            }
            if (hull && abs(q.x) > 2.2) {
                float ring = cover(q.z + 2.36, p.texel);
                o.albedo = mix(o.albedo, ORANGE * mix(0.92, 1.08, grime), ring * float(p.layout_ == LAYOUT_COWLING));
            }
        }
        if (wing && up > 0.0 && p.type == VIPER) {
            float walk = cover(plate(vec2(abs(q.x), q.z), vec2(0.76, 0.30), vec2(0.15, 0.80), 0.03), p.texel) * smoothstep(0.25, 0.45, fine + 0.12);
            o.albedo = mix(o.albedo, vec3(0.018), walk);
        }
    }

    // Seams and hatches collect dirt.
    float width = max(0.0028, p.texel * 0.8), dirtLine = smoothstep(width * 1.4, width * 0.3, seams.line) * min(0.0042 / width, 1.0);
    float hatch = hatchAt(p);
    dirtLine = max(dirtLine, smoothstep(width * 1.4, width * 0.3, abs(hatch)) * min(0.0042 / width, 1.0));
    float halo = exp(-seams.line * 38.0) * 0.13 * grime;
    float rivet = smoothstep(max(0.0085, p.texel), 0.003, seams.rivet) * seams.weight * min(0.0065 / p.texel, 1.0);
    o.albedo *= 1.0 - 0.72 * dirtLine;
    o.albedo *= 1.0 - halo - 0.20 * rivet;
    o.roughness += 0.16 * dirtLine + 0.10 * rivet + halo * 0.5;

    // Paint chips expose bright metal at leading edges, seams and hatches.
    float wearEdge = 0.0;
    if (wing || tail || fin) wearEdge = smoothstep(0.075, 0.0, p.panel.y);
    wearEdge = max(wearEdge, smoothstep(0.016, 0.0, seams.line) * 0.55);
    wearEdge = max(wearEdge, smoothstep(0.020, 0.0, abs(hatch)) * 0.70);
    if (p.layout_ == LAYOUT_COWLING) wearEdge = max(wearEdge, 0.25);
    float flake = fbm3(q * 34.0, 59u) * 0.5 + 0.5, area = fbm3(q * 2.3, 61u) * 0.5 + 0.5;
    float chip = smoothstep(0.80, 0.86, flake * 0.62 + wearEdge * 0.42 + (area - 0.5) * 0.36) * painted * step(0.05, wearEdge);
    o.albedo = mix(o.albedo, vec3(0.62, 0.62, 0.61), chip);
    o.metallic = mix(o.metallic, 1.0, chip);
    o.roughness = mix(o.roughness, 0.42, chip);

    // Exhaust soot along the slipstream
    float soot = 0.0;
    if (hull) {
        float start = p.type == KESTREL ? -0.74 : (p.type == VIPER ? -1.85 : -1.26);
        float height = p.type == VIPER ? 0.23 : (p.type == KESTREL ? 0.00 : -0.12);
        float along = q.z - start;
        float local = p.type == MANTA ? abs(abs(q.x) - 2.95) : abs(q.x);
        if (along > 0.0 && (p.type != MANTA || abs(q.x) > 1.6)) {
            float drop = height - 0.055 * along, spread = 0.15 + 0.075 * along;
            float streak = 0.55 + 0.6 * noise3(vec3(q.z * 0.9, q.y * 21.0, 3.0), 67u);
            soot = exp(-square((q.y - drop) / spread)) * exp(-along * (p.type == MANTA ? 0.85 : 0.55)) * smoothstep(0.0, 0.10, along) * streak * smoothstep(0.10, 0.30, local);
        }
        // Oil thrown back below the engine
        float belly = smoothstep(-0.35, -0.95, p.normal.y);
        float oil = smoothstep(0.30, 0.75, noise3(vec3(q.x * 19.0, q.z * 0.65, 5.0), 71u) * 0.5 + 0.5) * exp(-max(q.z + 1.2, 0.0) * 0.55) * belly;
        o.albedo *= 1.0 - 0.55 * oil;
        o.roughness = mix(o.roughness, 0.22, oil * 0.55);
        o.metallic *= 1.0 - 0.5 * oil;
    } else if (wing && p.type != MANTA) {
        // Gun smoke behind the muzzles
        float lanes = p.type == KESTREL ? min(abs(abs(q.x) - 2.62), abs(abs(q.x) - 2.92)) : abs(abs(q.x) - 2.30);
        soot = exp(-square(lanes / 0.055)) * smoothstep(0.95, 0.02, p.panel.y) * (0.35 + 0.5 * fine) * 0.8;
        // Inner wing behind the exhaust
        soot = max(soot, exp(-square((abs(q.x) - 0.62) / 0.24)) * smoothstep(-0.9, 0.2, q.z) * 0.32 * grime * step(0.0, up));
        // Casing and link chutes
        if (up < 0.0) {
            float slot = cover(plate(vec2(abs(q.x), q.z), vec2(p.type == KESTREL ? 2.77 : 2.30, 0.02), vec2(p.type == KESTREL ? 0.19 : 0.05, 0.035), 0.01), p.texel);
            o.albedo = mix(o.albedo, vec3(0.010), slot);
            o.metallic *= 1.0 - slot;
        }
    }
    soot = saturate(soot);
    o.albedo = mix(o.albedo, vec3(0.020, 0.018, 0.016), soot * 0.86);
    o.metallic *= 1.0 - 0.80 * soot;
    o.roughness = mix(o.roughness, 0.82, soot);

    // Rain and dust streaks along the airflow
    float dust = smoothstep(0.50, 0.95, grime) * 0.20;
    o.albedo = mix(o.albedo, o.albedo * vec3(0.78, 0.74, 0.66), dust);
    o.roughness += dust * 0.35;
    if (hull) {
        o.albedo = mix(o.albedo, vec3(0.42, 0.03, 0.02), stencil(vec2(q.z, q.y), vec2(1.42, -0.32), 2.0, p.texel) * 0.8);
        o.albedo = mix(o.albedo, vec3(0.03), stencil(vec2(q.z, q.y), vec2(-0.86, -0.08), 2.0, p.texel) * 0.7 * (1.0 - painted * 0.5));
    } else if (wing) {
        o.albedo = mix(o.albedo, vec3(0.42, 0.03, 0.02), stencil(vec2(abs(q.x), q.z), vec2(3.35, 0.70), 1.0, p.texel) * 0.8);
        o.albedo = mix(o.albedo, vec3(0.03), stencil(vec2(abs(q.x), q.z), vec2(1.52, 0.35), 2.0, p.texel) * 0.7);
    }
    o.roughness = clamp(o.roughness, 0.16, 0.95);
    return o;
}

float dial(vec2 p, vec2 center, float radius, float seed, float texel, out float mark) {
    vec2 q = p - center;
    float r = length(q), a = atan(q.y, q.x);
    float needleAngle = seed * 5.0;
    vec2 needle = vec2(cos(needleAngle), sin(needleAngle));
    float along = dot(q, needle), across = abs(q.x * needle.y - q.y * needle.x);
    mark = cover(max(across - radius * 0.05, max(-along - radius * 0.2, along - radius * 0.72)), texel);
    float tick = step(0.70, r / radius) * step(r / radius, 0.86) * smoothstep(0.90, 0.96, cos(a * 12.0));
    mark = max(mark, tick * 0.8);
    return r - radius;
}

Paint paintSurface(PaintInput p) {
    if (p.finish == SKIN) return paintSkin(p);
    vec3 q = p.position;
    float grime = fbm3(q * 5.0, 73u) * 0.5 + 0.5, fine = fbm3(q * 42.0, 79u) * 0.5 + 0.5;
    Paint o;
    o.albedo = vec3(0.3);
    o.metallic = 0.0;
    o.roughness = 0.6;
    o.occlusion = 1.0;
    vec3 accent = p.type == KESTREL ? YELLOW : ORANGE;
    if (p.finish == SPINNER || p.finish == COWL_RING) {
        o.albedo = accent * mix(0.90, 1.08, grime);
        o.roughness = 0.30 + 0.12 * grime;
        float ringLine = p.finish == SPINNER ? cover(abs(p.panel.x - 0.47) - 0.003, p.texel) : 0.0;
        o.albedo *= 1.0 - 0.6 * ringLine;
        float chip = smoothstep(0.80, 0.86, fine + (p.finish == COWL_RING ? 0.10 * smoothstep(-2.35, -2.42, q.z) : 0.0));
        o.albedo = mix(o.albedo, vec3(0.60), chip);
        o.metallic = chip;
    } else if (p.finish == STEEL) {
        o.albedo = vec3(0.40, 0.41, 0.41) * mix(0.7, 1.05, grime);
        o.metallic = 0.85;
        o.roughness = 0.42 + 0.2 * grime;
    } else if (p.finish == CHROME) {
        o.albedo = vec3(0.86);
        o.metallic = 1.0;
        o.roughness = 0.12;
    } else if (p.finish == RUBBER) {
        // Tread grooves run around the tire. The panel coordinate holds angle and relative radius.
        o.albedo = vec3(0.024, 0.023, 0.022) * mix(0.8, 1.5, grime);
        float tread = p.panel.y > 0.955 ? smoothstep(0.35, 0.65, abs(fract(q.x * 46.0) - 0.5) * 2.0) : 1.0;
        o.albedo *= mix(0.45, 1.0, tread);
        o.albedo = mix(o.albedo, vec3(0.13, 0.115, 0.095), smoothstep(0.90, 1.0, p.panel.y) * grime * 0.45);
        o.roughness = 0.86;
    } else if (p.finish == INTERIOR) {
        o.albedo = vec3(0.115, 0.130, 0.070) * mix(0.55, 1.05, grime);
        o.roughness = 0.74;
        o.metallic = 0.1;
    } else if (p.finish == ENGINE) {
        o.albedo = vec3(0.24, 0.235, 0.225) * mix(0.45, 1.05, grime);
        o.metallic = 0.75;
        o.roughness = 0.52;
    } else if (p.finish == EXHAUST) {
        o.albedo = mix(vec3(0.30, 0.20, 0.13), vec3(0.11, 0.095, 0.085), grime);
        o.metallic = 0.8;
        o.roughness = 0.62;
    } else if (p.finish == COCKPIT) {
        o.albedo = vec3(0.062, 0.078, 0.052) * mix(0.75, 1.1, grime);
        o.roughness = 0.68;
    } else if (p.finish == CLOTH) {
        o.albedo = vec3(0.145, 0.122, 0.078) * mix(0.75, 1.15, fine);
        o.roughness = 0.92;
    } else if (p.finish == LEATHER) {
        o.albedo = vec3(0.105, 0.052, 0.026) * mix(0.7, 1.25, fine);
        o.roughness = 0.55;
    } else if (p.finish == FACE) {
        o.albedo = vec3(0.46, 0.29, 0.21);
        o.roughness = 0.55;
    } else if (p.finish == HARNESS) {
        o.albedo = vec3(0.36, 0.33, 0.25) * mix(0.8, 1.1, fine);
        o.roughness = 0.9;
    } else if (p.finish == BLADE) {
        o.albedo = p.type == VIPER ? vec3(0.030, 0.036, 0.024) : vec3(0.020, 0.021, 0.024);
        o.roughness = 0.40 + 0.15 * grime;
        float tip = cover(0.905 - p.panel.x, 0.004);
        o.albedo = mix(o.albedo, p.type == KESTREL ? YELLOW : (p.type == VIPER ? WHITE : ORANGE), tip);
        float worn = smoothstep(0.74, 0.86, fine * 0.6 + saturate(p.panel.y) * 0.45);
        o.albedo = mix(o.albedo, vec3(0.55), worn);
        o.metallic = worn;
    } else if (p.finish == TORN) {
        o.albedo = ALUMINUM * mix(0.35, 0.95, fine);
        o.metallic = 0.9;
        o.roughness = 0.48;
    } else if (p.finish == ROCKET_BODY) {
        o.albedo = vec3(0.105, 0.115, 0.075) * mix(0.85, 1.1, grime);
        float band = cover(abs(p.panel.x - 0.12) - 0.018, p.texel);
        o.albedo = mix(o.albedo, YELLOW, band);
        o.roughness = 0.5;
    } else if (p.finish == ROCKET_HEAD) {
        o.albedo = vec3(0.090, 0.095, 0.100) * mix(0.85, 1.1, grime);
        float band = cover(abs(p.panel.x - 0.33) - 0.014, p.texel);
        o.albedo = mix(o.albedo, RED * 1.3, band);
        o.roughness = 0.42;
        o.metallic = 0.3;
    } else if (p.finish == LIGHT_RED) {
        o.albedo = vec3(0.60, 0.02, 0.015);
        o.roughness = 0.12;
    } else if (p.finish == LIGHT_GREEN) {
        o.albedo = vec3(0.02, 0.42, 0.13);
        o.roughness = 0.12;
    } else if (p.finish == LIGHT_WHITE) {
        o.albedo = vec3(0.75);
        o.roughness = 0.12;
    } else if (p.finish == HUB) {
        o.albedo = (p.type == KESTREL ? vec3(0.60, 0.61, 0.62) : vec3(0.16, 0.17, 0.15)) * mix(0.75, 1.05, grime);
        o.metallic = p.type == KESTREL ? 0.9 : 0.2;
        o.roughness = 0.45;
    } else if (p.finish == PANEL) {
        o.albedo = vec3(0.016);
        o.roughness = 0.6;
        // Two rows of round instruments
        float marks = 0.0, face = 1.0;
        for (int i = 0; i < 9; ++i) {
            bool top = i < 5;
            vec2 center = top ? vec2(-0.196 + 0.098 * float(i), 0.052) : vec2(-0.150 + 0.100 * float(i - 5), -0.052);
            float mark, d = dial(p.panel, center, top ? 0.041 : 0.036, unit(hash(uint(i) + 5u)), p.texel, mark);
            float inside = cover(d, p.texel), rim = cover(abs(d) - 0.003, p.texel);
            o.albedo = mix(o.albedo, vec3(0.008), inside);
            o.albedo = mix(o.albedo, vec3(0.62, 0.64, 0.52), inside * mark);
            o.albedo = mix(o.albedo, vec3(0.20), rim);
            o.roughness = mix(o.roughness, 0.12, inside);
        }
    } else if (p.finish == FRAME) {
        o.albedo = p.type == KESTREL ? ALUMINUM * 0.92 : (p.type == VIPER ? OLIVE * 0.9 : vec3(0.105, 0.140, 0.165));
        o.metallic = p.type == KESTREL ? 1.0 : 0.0;
        o.roughness = p.type == KESTREL ? 0.36 : 0.55;
    } else if (p.finish == BARREL) {
        o.albedo = vec3(0.052, 0.052, 0.056);
        o.metallic = 0.7;
        o.roughness = 0.42;
    } else if (p.finish == GLAZING) {
        o.albedo = vec3(0.03, 0.04, 0.04);
        o.roughness = 0.06;
    }
    return o;
}

#endif
