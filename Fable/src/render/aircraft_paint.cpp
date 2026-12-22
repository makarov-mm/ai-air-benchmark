// BREAKWATER - aircraft paint baking. Colors are evaluated in the body frame of the aircraft, so markings
// are continuous across neighboring surfaces.
#include "render/aircraft_paint.h"

#include <algorithm>

#include "core/noise.h"
#include "core/util.h"
#include "render/font.h"

namespace bw {
namespace {

struct PaintOut {
    Vec3 albedo{0.5f, 0.5f, 0.5f};
    float metal = 0.0f, roughness = 0.5f, height = 0.0f, ao = 1.0f;
};

struct Livery {
    AircraftType type;
    const AircraftSpec* spec;
};

float lineMask(float d, float halfWidth) { return 1.0f - smoothstep(halfWidth * 0.6f, halfWidth * 1.4f, absf(d)); }
float band(float v, float lo, float hi, float soft) { return smoothstep(lo - soft, lo + soft, v) * (1.0f - smoothstep(hi - soft, hi + soft, v)); }
// Distance to the nearest multiple of 'period'.
float gridDistance(float v, float period) { float f = v / period; return absf(f - std::floor(f + 0.5f)) * period; }

// Four-pointed star: 1 inside. 'outer' and 'inner' are the radii of the tips and of the notches.
float starMask(float a, float b, float outer, float inner, float soft) {
    float x = absf(a), y = absf(b);
    if (y > x) std::swap(x, y); // fold to the first octant: the tip is on the x axis
    // Edge from the tip (outer, 0) to the notch (inner / sqrt 2, inner / sqrt 2).
    float nx = inner * 0.70710678f, ny = inner * 0.70710678f;
    float ex = nx - outer, ey = ny;
    float d = ((x - outer) * ey - y * ex) / std::sqrt(ex * ex + ey * ey); // > 0 outside
    return 1.0f - smoothstep(-soft, soft, d);
}

// Number "07" in bold strokes. (u, v) in meters, origin at the lower left of the text, height h.
float numberMask(float u, float v, float h) {
    float unit = h / kFontCapHeight;
    float gx = u / unit, gy = v / unit + kFontBaseline;
    float adv0 = fontAdvance('0' - 32);
    float d = minf(fontDistance('0' - 32, gx, gy), fontDistance('7' - 32, gx - adv0 - 0.4f, gy));
    return 1.0f - smoothstep(0.58f, 0.72f, d);
}

// Player emblem: white compass star in a navy circle with a white ring.
void compassEmblem(float a, float b, Vec3& albedo, float& metal, float& rough) {
    float r = std::sqrt(a * a + b * b);
    if (r > 1.02f) return;
    float disc = 1.0f - smoothstep(0.98f, 1.02f, r);
    Vec3 navy{0.030f, 0.055f, 0.160f}, white{0.86f, 0.86f, 0.82f};
    Vec3 c = navy;
    float ring = band(r, 0.84f, 0.93f, 0.012f);
    float c45 = 0.70710678f;
    float longStar = starMask(a, b, 0.76f, 0.24f, 0.015f);
    float shortStar = starMask(a * c45 - b * c45, a * c45 + b * c45, 0.44f, 0.22f, 0.015f);
    c = lerp(c, white, maxf(maxf(ring, longStar), shortStar * 0.999f));
    // Small center dot in navy.
    c = lerp(c, navy, 1.0f - smoothstep(0.07f, 0.09f, r));
    albedo = lerp(albedo, c, disc);
    metal = lerpf(metal, 0.0f, disc);
    rough = lerpf(rough, 0.45f, disc);
}

// Hostile emblem: orange diamond with a dark border.
void diamondEmblem(float a, float b, Vec3& albedo, float& metal, float& rough) {
    float m = absf(a) + absf(b);
    if (m > 1.03f) return;
    float inside = 1.0f - smoothstep(0.98f, 1.02f, m);
    Vec3 c = lerp(Vec3{0.88f, 0.36f, 0.03f}, Vec3{0.035f, 0.035f, 0.04f}, smoothstep(0.74f, 0.78f, m));
    albedo = lerp(albedo, c, inside);
    metal = lerpf(metal, 0.0f, inside);
    rough = lerpf(rough, 0.45f, inside);
}

PaintOut paintSurface(const Livery& lv, PaintKind kind, Vec3 p, Vec3 n) {
    PaintOut o;
    const AircraftSpec& spec = *lv.spec;
    AircraftType type = lv.type;
    float ax = absf(p.x);
    bool wingLike = kind == PaintKind::Wing || kind == PaintKind::Aileron;
    bool tailPlane = kind == PaintKind::Stabilizer || kind == PaintKind::Elevator;
    bool vertical = kind == PaintKind::Fin || kind == PaintKind::Rudder;
    bool fabric = kind == PaintKind::Aileron || kind == PaintKind::Elevator || kind == PaintKind::Rudder;
    bool body = kind == PaintKind::Fuselage || kind == PaintKind::Nacelle;
    bool upper = n.y > 0.0f;
    uint32_t seed = kWorldSeed + 4000u + static_cast<uint32_t>(type) * 97u;

    if (kind == PaintKind::Glass) {
        o.albedo = {0.5f, 0.5f, 0.5f};
        return o;
    }
    if (kind == PaintKind::Structure) {
        float nz = gradientNoise3(p.x * 9.0f, p.y * 9.0f, p.z * 9.0f, seed);
        o.albedo = Vec3{0.27f, 0.33f, 0.17f} * (0.85f + 0.2f * nz);
        o.roughness = 0.75f;
        return o;
    }
    if (kind == PaintKind::Blade) {
        // Dark blades with yellow tips; the radius is measured from the nearest propeller hub.
        float best = 1e9f, radius = 1.5f;
        for (int e = 0; e < spec.engineCount; ++e) {
            Vec3 hub = spec.engines[static_cast<size_t>(e)].pos;
            float r = std::sqrt(sqr(p.x - hub.x) + sqr(p.y - hub.y));
            if (r < best) { best = r; radius = spec.engines[static_cast<size_t>(e)].propDiameter * 0.5f; }
        }
        float tip = smoothstep(radius - 0.14f, radius - 0.12f, best);
        o.albedo = lerp(Vec3{0.028f, 0.028f, 0.03f}, Vec3{0.85f, 0.62f, 0.04f}, tip);
        o.roughness = 0.42f;
        o.metal = 0.0f;
        return o;
    }

    // ---- Base livery ----
    Vec3 base;
    float metal = 0.0f, rough = 0.5f;
    Vec3 bareMetal{0.80f, 0.81f, 0.83f};
    float camoNoise = fbm3(p.x * 0.55f, p.y * 0.8f, p.z * 0.55f, 3, 2.0f, 0.5f, seed + 7u);
    if (type == AircraftType::Kestrel) {
        // Brushed aluminum with a navy upper fuselage and wing tips.
        float brushed = gradientNoise3(p.x * 3.0f, p.y * 40.0f, p.z * 1.2f, seed) * 0.5f + gradientNoise3(p.x * 40.0f, p.y * 3.0f, p.z * 1.4f, seed + 1u) * 0.5f;
        base = bareMetal * (0.94f + 0.06f * brushed);
        metal = 0.92f;
        rough = 0.40f + 0.09f * brushed;
        Vec3 navy{0.030f, 0.055f, 0.160f};
        float navyMask = 0.0f;
        if (kind == PaintKind::Fuselage) {
            // Upper decking: everything above a line that drops slightly toward the tail.
            float lineY = 0.30f - 0.03f * p.z + (p.z > 4.2f ? (p.z - 4.2f) * 0.10f : 0.0f);
            navyMask = smoothstep(lineY - 0.006f, lineY + 0.006f, p.y);
            // Yellow cowling ring.
            float ring = band(p.z, -2.47f, -2.14f, 0.006f);
            base = lerp(base, Vec3{0.86f, 0.62f, 0.045f}, ring);
            metal = lerpf(metal, 0.0f, ring);
            rough = lerpf(rough, 0.42f, ring);
            navyMask *= 1.0f - ring;
            // Red tail band.
            float red = band(p.z, 4.02f, 4.46f, 0.006f);
            base = lerp(base, Vec3{0.62f, 0.045f, 0.035f}, red);
            metal = lerpf(metal, 0.0f, red);
            rough = lerpf(rough, 0.42f, red);
            navyMask *= 1.0f - red;
        }
        if (wingLike) navyMask = smoothstep(4.90f, 4.912f, ax);
        if (vertical) navyMask = smoothstep(1.56f, 1.572f, p.y) * 0.0f;
        base = lerp(base, navy, navyMask);
        metal = lerpf(metal, 0.0f, navyMask);
        rough = lerpf(rough, 0.46f, navyMask);
        if (fabric) { metal *= 0.55f; rough = maxf(rough, 0.5f); base = lerp(base, base * 0.9f, 0.5f); }
        // Number 07 and emblems.
        if (kind == PaintKind::Fuselage && ax > 0.12f && p.y < 0.3f) {
            float u = p.x < 0.0f ? p.z - 2.46f : 3.62f - p.z;
            float m = numberMask(u, p.y + 0.30f, 0.60f);
            base = lerp(base, Vec3{0.88f, 0.88f, 0.84f}, m);
            metal = lerpf(metal, 0.0f, m);
            rough = lerpf(rough, 0.45f, m);
            compassEmblem((p.z - 1.93f) / 0.31f, (p.y - 0.0f) / 0.31f, base, metal, rough);
        }
        if (wingLike) compassEmblem((ax - 3.72f) / 0.54f, (p.z - 0.32f) / 0.54f, base, metal, rough);
    } else if (type == AircraftType::Viper) {
        Vec3 olive = Vec3{0.118f, 0.150f, 0.078f} * (0.92f + 0.14f * camoNoise);
        Vec3 pale = Vec3{0.52f, 0.57f, 0.60f};
        float under = 0.0f;
        if (body) under = 1.0f - smoothstep(-0.34f, -0.30f, p.y + 0.04f * std::sin(p.z * 2.3f));
        else if (!vertical) under = upper ? 0.0f : smoothstep(0.0f, 0.25f, -n.y);
        base = lerp(olive, pale, under);
        rough = 0.56f;
        if (kind == PaintKind::Fuselage) {
            // Orange nose.
            float nose = 1.0f - smoothstep(-2.02f, -2.0f, p.z + 0.12f * p.y);
            base = lerp(base, Vec3{0.86f, 0.33f, 0.03f}, nose);
        }
        if (vertical) {
            // Two diagonal white stripes across the fin and rudder.
            float dgn = (p.z - 4.95f) * 0.78f - (p.y - 1.15f) * 0.62f;
            float stripes = band(dgn, -0.26f, -0.08f, 0.006f) + band(dgn, 0.08f, 0.26f, 0.006f);
            base = lerp(base, Vec3{0.86f, 0.86f, 0.82f}, saturate(stripes) * band(p.y, 0.45f, 1.95f, 0.01f));
        }
        if (fabric) rough = 0.62f;
        if (kind == PaintKind::Fuselage && ax > 0.12f) diamondEmblem((p.z - 1.95f) / 0.30f, (p.y - 0.02f) / 0.30f, base, metal, rough);
        if (wingLike) diamondEmblem((ax - 3.45f) / 0.52f, (p.z - 0.30f) / 0.52f, base, metal, rough);
    } else {
        // Blue-gray camouflage in two tones over a pale underside.
        Vec3 light{0.215f, 0.275f, 0.330f}, dark{0.105f, 0.145f, 0.195f}, pale{0.50f, 0.56f, 0.62f};
        float blotch = smoothstep(-0.05f, 0.05f, camoNoise + 0.25f * gradientNoise3(p.x * 1.7f, p.y * 1.7f, p.z * 1.7f, seed + 9u));
        Vec3 top = lerp(dark, light, blotch);
        float under = 0.0f;
        if (kind == PaintKind::Fuselage) under = 1.0f - smoothstep(-0.36f, -0.30f, p.y);
        else if (kind == PaintKind::Nacelle) under = 1.0f - smoothstep(-0.30f, -0.22f, p.y - spec.engines[0].pos.y);
        else if (!vertical) under = upper ? 0.0f : smoothstep(0.0f, 0.25f, -n.y);
        base = lerp(top, pale, under);
        rough = 0.58f;
        if (kind == PaintKind::Nacelle) {
            // Orange ring around the front of each cowling.
            float hubZ = spec.engines[0].pos.z;
            float ring = band(p.z, hubZ + 0.16f, hubZ + 0.50f, 0.008f);
            base = lerp(base, Vec3{0.86f, 0.34f, 0.03f}, ring);
        }
        if (wingLike && upper) {
            // White chevrons outboard of the engines.
            float lx = absf(ax - 4.85f);
            float cz = (p.z - 0.25f) + lx * 0.85f;
            float chev = (band(cz, -0.12f, 0.10f, 0.008f) + band(cz, 0.32f, 0.54f, 0.008f)) * (1.0f - smoothstep(0.60f, 0.61f, lx));
            base = lerp(base, Vec3{0.86f, 0.86f, 0.82f}, saturate(chev));
        }
        if (kind == PaintKind::Fuselage && ax > 0.2f) diamondEmblem((p.z - 3.3f) / 0.42f, (p.y - 0.12f) / 0.42f, base, metal, rough);
        if (wingLike) diamondEmblem((ax - 7.0f) / 0.68f, (p.z - 0.50f) / 0.68f, base, metal, rough);
        if (fabric) rough = 0.64f;
    }

    // ---- Wheel wells (painted recess under the wing roots and belly of the single-engine types) ----
    float well = 0.0f;
    if (type != AircraftType::Manta) {
        float pz = spec.wheels[0].pos.z;
        float inZ = band(p.z, pz - 0.40f, pz + 0.42f, 0.01f);
        if (kind == PaintKind::Wing && !upper) well = inZ * band(ax, 0.3f, spec.wheels[1].pos.x + 0.16f, 0.01f) * smoothstep(0.3f, 0.6f, -n.y);
        if (kind == PaintKind::Fuselage && n.y < -0.55f) well = inZ * (1.0f - smoothstep(0.78f, 0.8f, ax)) * smoothstep(0.06f, 0.07f, ax);
    }

    // ---- Panel lines ----
    float line = 0.0f;
    if (body) {
        line = maxf(line, lineMask(gridDistance(p.z + 0.21f, 0.58f), 0.0045f));
        line = maxf(line, lineMask(p.y - 0.24f, 0.004f) * (kind == PaintKind::Fuselage ? 1.0f : 0.0f));
        line = maxf(line, lineMask(p.y + 0.28f, 0.004f) * (kind == PaintKind::Fuselage ? 1.0f : 0.0f));
        if (kind == PaintKind::Fuselage) line = maxf(line, lineMask(ax, 0.004f) * (upper ? 0.0f : 1.0f));
        // Cowling panels and access hatches.
        if (type != AircraftType::Manta && p.z < -0.8f) line = maxf(line, lineMask(gridDistance(std::atan2(p.y, p.x) + 0.39f, 0.785f) * 0.5f, 0.004f));
    } else if (wingLike || tailPlane) {
        line = maxf(line, lineMask(gridDistance(ax + 0.1f, wingLike ? 0.47f : 0.36f), 0.004f));
        if (!fabric) {
            line = maxf(line, lineMask(p.z - (wingLike ? -0.30f : 5.05f), 0.004f));
            line = maxf(line, lineMask(p.z - (wingLike ? 0.62f : 5.35f), 0.004f) * (wingLike ? 1.0f : 0.0f));
        }
    } else if (vertical) {
        line = maxf(line, lineMask(gridDistance(p.y + 0.05f, 0.34f), 0.004f));
    }
    // Rivet rows next to the panel lines (only the largest rows are resolved by the atlas).
    float rivet = 0.0f;
    if (body && !fabric) {
        float row = gridDistance(p.z + 0.21f - 0.03f, 0.58f);
        float along = gridDistance(p.y, 0.05f) + (ax < 0.2f ? gridDistance(p.x, 0.05f) : 0.0f);
        rivet = (1.0f - smoothstep(0.004f, 0.008f, row)) * (1.0f - smoothstep(0.006f, 0.012f, along));
    }

    // ---- Weathering ----
    float streak = fbm3(p.x * 5.0f, p.y * 5.0f, p.z * 0.9f, 3, 2.0f, 0.5f, seed + 21u);
    float grime = fbm3(p.x * 2.1f, p.y * 2.1f, p.z * 2.1f, 3, 2.0f, 0.5f, seed + 33u);
    float fine = gradientNoise3(p.x * 38.0f, p.y * 38.0f, p.z * 38.0f, seed + 45u);
    // Chipped paint on leading edges, the cowling lip and the walkways at the wing roots.
    float chipZone = 0.0f;
    if ((wingLike || tailPlane) && n.z < -0.55f) chipZone = smoothstep(0.55f, 0.9f, -n.z);
    if (vertical && n.z < -0.6f) chipZone = 0.8f;
    if (kind == PaintKind::Fuselage && p.z < spec.engines[0].pos.z + 0.35f && type != AircraftType::Manta) chipZone = 0.7f;
    if (kind == PaintKind::Nacelle && p.z < spec.engines[0].pos.z + 0.3f) chipZone = 0.6f;
    if (kind == PaintKind::Wing && upper && ax < 1.25f && ax > 0.55f && p.z > -0.3f) chipZone = maxf(chipZone, 0.45f);
    float chips = chipZone * smoothstep(0.84f - 0.16f * chipZone, 0.94f, fine * 0.5f + 0.5f + 0.22f * grime);
    if (metal < 0.5f) {
        base = lerp(base, Vec3{0.62f, 0.63f, 0.65f}, chips);
        metal = lerpf(metal, 1.0f, chips);
        rough = lerpf(rough, 0.36f, chips);
    } else {
        base = lerp(base, base * 0.82f, chips * 0.6f);
        rough = lerpf(rough, 0.5f, chips * 0.6f);
    }
    // Exhaust stains.
    float soot = 0.0f;
    for (int e = 0; e < 2; ++e) {
        Vec3 x = spec.exhaust[static_cast<size_t>(e)];
        float dz = p.z - x.z;
        if (dz < -0.1f || dz > 3.2f) continue;
        float width = 0.10f + 0.085f * dz;
        float lateral = type == AircraftType::Manta ? std::sqrt(sqr(p.x - x.x) + sqr((p.y - x.y) * 0.5f)) : absf(p.y - (x.y + 0.05f * dz));
        bool sameSide = type == AircraftType::Manta ? true : (p.x * x.x > 0.0f && ax > 0.2f);
        if (!sameSide) continue;
        if (type != AircraftType::Manta && kind != PaintKind::Fuselage) continue;
        float s = std::exp(-sqr(lateral / width)) * (1.0f - smoothstep(0.3f, 3.2f, dz)) * smoothstep(-0.1f, 0.15f, dz);
        soot = maxf(soot, s * (0.65f + 0.5f * streak));
    }
    // Gun powder residue behind the muzzles and shell ejection ports under the wing.
    float port = 0.0f;
    if (kind == PaintKind::Wing) {
        for (int g = 0; g < spec.gunCount; ++g) {
            Vec3 gp = spec.guns[static_cast<size_t>(g)];
            float dx = absf(p.x - gp.x);
            if (dx > 0.3f) continue;
            float dz = p.z - gp.z;
            float s = std::exp(-sqr(dx / (0.035f + 0.05f * maxf(dz, 0.0f)))) * band(dz, 0.0f, 0.9f, 0.08f) * (0.6f + 0.5f * streak);
            soot = maxf(soot, s * 0.75f);
            if (!upper) port = maxf(port, band(dz, 0.55f, 0.68f, 0.004f) * (1.0f - smoothstep(0.022f, 0.026f, dx)));
        }
    }
    base = lerp(base, Vec3{0.025f, 0.023f, 0.022f}, saturate(soot) * 0.82f);
    rough = lerpf(rough, 0.8f, saturate(soot));
    metal = lerpf(metal, 0.0f, saturate(soot) * 0.8f);
    // Oil and dirt streaks along the airflow, a little darker on the underside.
    float dirt = smoothstep(0.05f, 0.6f, streak * 0.7f + grime * 0.5f) * (upper ? 0.16f : 0.30f);
    if (body && p.y < -0.2f) dirt += 0.12f * smoothstep(0.0f, 0.5f, grime + 0.3f);
    base = base * (1.0f - dirt * 0.75f);
    rough = minf(rough + dirt * 0.35f, 1.0f);
    // Fabric surfaces show their rib tapes.
    if (fabric) {
        float tape = lineMask(gridDistance(vertical ? p.y : ax, 0.17f), 0.012f);
        base = base * (1.0f + 0.06f * tape);
        o.height += tape * 0.0006f;
    }

    // Panel lines and rivets darken and dent the surface.
    base = base * (1.0f - 0.55f * line) * (1.0f - 0.25f * rivet);
    rough = lerpf(rough, 0.7f, line * 0.7f);
    o.height += -0.0012f * line - 0.0004f * rivet + 0.00012f * fine;
    // Wheel wells and ports.
    base = lerp(base, Vec3{0.035f, 0.04f, 0.035f} * (0.8f + 0.5f * (grime * 0.5f + 0.5f)), well);
    metal = lerpf(metal, 0.0f, well);
    rough = lerpf(rough, 0.85f, well);
    o.height -= 0.004f * well;
    base = lerp(base, Vec3{0.01f, 0.01f, 0.01f}, port);
    o.ao = (1.0f - 0.45f * well) * (1.0f - 0.2f * line);

    o.albedo = base;
    o.metal = metal;
    o.roughness = rough;
    return o;
}

uint8_t toByte(float v) { return static_cast<uint8_t>(clampf(v, 0.0f, 1.0f) * 255.0f + 0.5f); }

} // namespace

void layoutPaintAtlas(std::vector<PaintPatch>& patches, std::vector<PaintSwatch>& swatches, int atlasSize) {
    const int pad = 3;
    // Swatches occupy the first rows.
    int perRow = atlasSize / (kSwatchSize + 1);
    int swatchRows = static_cast<int>((swatches.size() + static_cast<size_t>(perRow) - 1) / static_cast<size_t>(perRow));
    for (size_t i = 0; i < swatches.size(); ++i) {
        swatches[i].px = static_cast<int>(i % static_cast<size_t>(perRow)) * (kSwatchSize + 1);
        swatches[i].py = static_cast<int>(i / static_cast<size_t>(perRow)) * (kSwatchSize + 1);
    }
    int top = swatchRows * (kSwatchSize + 1) + pad;
    float area = 0.0f;
    for (const PaintPatch& p : patches) area += p.lengthS * p.lengthT;
    float density = std::sqrt(0.86f * static_cast<float>(atlasSize) * static_cast<float>(atlasSize - top) / maxf(area, 0.01f));
    density = minf(density, 300.0f);
    std::vector<size_t> order(patches.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    for (int attempt = 0; attempt < 60; ++attempt) {
        for (PaintPatch& p : patches) {
            p.pw = clampi(static_cast<int>(p.lengthS * density + 0.5f), 2, atlasSize - 2 * pad);
            p.ph = clampi(static_cast<int>(p.lengthT * density + 0.5f), 2, atlasSize - top - 2 * pad);
        }
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return patches[a].ph != patches[b].ph ? patches[a].ph > patches[b].ph : a < b; });
        int x = pad, y = top, rowH = 0;
        bool fits = true;
        for (size_t idx : order) {
            PaintPatch& p = patches[idx];
            if (x + p.pw + pad > atlasSize) { x = pad; y += rowH + pad; rowH = 0; }
            if (y + p.ph + pad > atlasSize) { fits = false; break; }
            p.px = x; p.py = y;
            x += p.pw + pad;
            rowH = std::max(rowH, p.ph);
        }
        if (fits) return;
        density *= 0.95f;
    }
}

void bakePaintAtlas(AircraftType type, const std::vector<PaintPatch>& patches, const std::vector<PaintSwatch>& swatches, int atlasSize, PaintAtlas& atlas) {
    atlas.size = atlasSize;
    size_t texels = static_cast<size_t>(atlasSize) * static_cast<size_t>(atlasSize);
    atlas.albedo.assign(texels * 4, 0);
    atlas.normal.assign(texels * 4, 0);
    // Neutral background: mid gray, flat normal.
    for (size_t i = 0; i < texels; ++i) {
        atlas.albedo[i * 4 + 0] = 128; atlas.albedo[i * 4 + 1] = 128; atlas.albedo[i * 4 + 2] = 128; atlas.albedo[i * 4 + 3] = 0;
        atlas.normal[i * 4 + 0] = 128; atlas.normal[i * 4 + 1] = 128; atlas.normal[i * 4 + 2] = 128; atlas.normal[i * 4 + 3] = 255;
    }
    for (const PaintSwatch& s : swatches) {
        for (int y = 0; y < kSwatchSize; ++y) {
            for (int x = 0; x < kSwatchSize; ++x) {
                size_t i = (static_cast<size_t>(s.py + y) * static_cast<size_t>(atlasSize) + static_cast<size_t>(s.px + x)) * 4;
                atlas.albedo[i + 0] = toByte(s.color.x); atlas.albedo[i + 1] = toByte(s.color.y); atlas.albedo[i + 2] = toByte(s.color.z);
                atlas.albedo[i + 3] = toByte(s.metal);
                atlas.normal[i + 0] = 128; atlas.normal[i + 1] = 128; atlas.normal[i + 2] = toByte(s.roughness);
                // Emissive swatches are marked through the occlusion channel (values above 1 are not needed elsewhere).
                atlas.normal[i + 3] = s.emissive > 0.5f ? 0 : 255;
            }
        }
    }
    Livery lv{type, &aircraftSpec(type)};
    parallelFor(static_cast<int>(patches.size()), [&](int i0, int i1) {
        std::vector<PaintOut> buf;
        for (int pi = i0; pi < i1; ++pi) {
            const PaintPatch& p = patches[static_cast<size_t>(pi)];
            buf.assign(static_cast<size_t>(p.pw) * static_cast<size_t>(p.ph), PaintOut{});
            for (int j = 0; j < p.ph; ++j) {
                float t = p.ph > 1 ? static_cast<float>(j) / static_cast<float>(p.ph - 1) : 0.5f;
                for (int i = 0; i < p.pw; ++i) {
                    float s = p.pw > 1 ? static_cast<float>(i) / static_cast<float>(p.pw - 1) : 0.5f;
                    Vec3 pos = p.fn(s, t);
                    const float e = 2e-3f;
                    float s0 = maxf(s - e, 0.0f), s1 = minf(s + e, 1.0f), t0 = maxf(t - e, 0.0f), t1 = minf(t + e, 1.0f);
                    Vec3 n = normalizeOr(cross(p.fn(s1, t) - p.fn(s0, t), p.fn(s, t1) - p.fn(s, t0)), Vec3{0.0f, 1.0f, 0.0f});
                    if (p.flip) n = -n;
                    buf[static_cast<size_t>(j) * static_cast<size_t>(p.pw) + static_cast<size_t>(i)] = paintSurface(lv, p.kind, pos, n);
                }
            }
            float metersPerTexelS = p.lengthS / static_cast<float>(p.pw), metersPerTexelT = p.lengthT / static_cast<float>(p.ph);
            auto at = [&](int i, int j) -> const PaintOut& {
                return buf[static_cast<size_t>(clampi(j, 0, p.ph - 1)) * static_cast<size_t>(p.pw) + static_cast<size_t>(clampi(i, 0, p.pw - 1))];
            };
            // Write the rectangle plus a two texel border (clamped) so that filtering never reaches the background.
            for (int j = -2; j < p.ph + 2; ++j) {
                for (int i = -2; i < p.pw + 2; ++i) {
                    int ax = p.px + i, ay = p.py + j;
                    if (ax < 0 || ay < 0 || ax >= atlasSize || ay >= atlasSize) continue;
                    const PaintOut& o = at(i, j);
                    float dhds = (at(i + 1, j).height - at(i - 1, j).height) / (2.0f * metersPerTexelS);
                    float dhdt = (at(i, j + 1).height - at(i, j - 1).height) / (2.0f * metersPerTexelT);
                    Vec3 tn = normalize(Vec3{-dhds * 2.2f, -dhdt * 2.2f, 1.0f});
                    size_t k = (static_cast<size_t>(ay) * static_cast<size_t>(atlasSize) + static_cast<size_t>(ax)) * 4;
                    atlas.albedo[k + 0] = toByte(o.albedo.x); atlas.albedo[k + 1] = toByte(o.albedo.y); atlas.albedo[k + 2] = toByte(o.albedo.z);
                    atlas.albedo[k + 3] = toByte(o.metal);
                    atlas.normal[k + 0] = toByte(tn.x * 0.5f + 0.5f); atlas.normal[k + 1] = toByte(tn.y * 0.5f + 0.5f);
                    atlas.normal[k + 2] = toByte(o.roughness);
                    atlas.normal[k + 3] = toByte(maxf(o.ao, 0.02f));
                }
            }
        }
    });
}

} // namespace bw
