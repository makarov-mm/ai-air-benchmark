// BREAKWATER - world generation (terrain, feature map, shadow sweep, clouds) and spatial queries.
#include "sim/world.h"

#include <algorithm>

#include "core/util.h"

namespace bw {

Vec3 sunDirection() {
    float az = kSunAzimuthDeg * kDegToRad, el = kSunElevationDeg * kDegToRad;
    return normalize(Vec3{std::sin(az) * std::cos(el), std::sin(el), -std::cos(az) * std::cos(el)});
}

float airDensity(float altitude) {
    float h = clampf(altitude, -500.0f, 12000.0f);
    return 1.225f * std::pow(1.0f - 2.25577e-5f * h, 4.2559f);
}

float HeightField::sample(float x, float z) const {
    float fx = (x - originX) / cell, fz = (z - originZ) / cell;
    float maxIdx = static_cast<float>(size - 1);
    fx = clampf(fx, 0.0f, maxIdx);
    fz = clampf(fz, 0.0f, maxIdx);
    int ix = static_cast<int>(fx), iz = static_cast<int>(fz);
    if (ix >= size - 1) ix = size - 2;
    if (iz >= size - 1) iz = size - 2;
    float tx = fx - static_cast<float>(ix), tz = fz - static_cast<float>(iz);
    const float* row0 = &data[static_cast<size_t>(iz) * static_cast<size_t>(size) + static_cast<size_t>(ix)];
    const float* row1 = row0 + size;
    float a = row0[0] + (row0[1] - row0[0]) * tx;
    float b = row1[0] + (row1[1] - row1[0]) * tx;
    return a + (b - a) * tz;
}

// =================================================================================================
// Terrain design function (east / north coordinates).
// =================================================================================================
namespace {

struct Ellipse {
    float e, n, re, rn, rot;
};

// Approximate signed distance (meters, positive inside) to an ellipse outline.
float ellipseMask(float e, float n, const Ellipse& el) {
    float de = e - el.e, dn = n - el.n;
    float c = std::cos(el.rot), s = std::sin(el.rot);
    float pu = de * c + dn * s, pv = -de * s + dn * c;
    float u = pu / el.re, v = pv / el.rn;
    float r = std::sqrt(u * u + v * v);
    if (r < 1e-3f) return minf(el.re, el.rn);
    float g = std::sqrt(sqr(u / el.re) + sqr(v / el.rn));
    return (1.0f - r) * r / g;
}

float bump2(float u, float v) { return std::exp(-(u * u + v * v) * 1.5f); }
// 1 inside [lo, hi], falling smoothly to 0 over 'soft' meters outside.
float softBox(float v, float lo, float hi, float soft) {
    return smoothstep(lo - soft, lo, v) * (1.0f - smoothstep(hi, hi + soft, v));
}
float cosBump(float t) {
    t = clampf(t, -1.0f, 1.0f);
    return 0.5f + 0.5f * std::cos(t * kPi);
}

constexpr uint32_t kSeedCoast = kWorldSeed ^ 0x1001u;
constexpr uint32_t kSeedElev = kWorldSeed ^ 0x2002u;
constexpr uint32_t kSeedDetail = kWorldSeed ^ 0x3003u;
constexpr uint32_t kSeedRidge = kWorldSeed ^ 0x4004u;
constexpr float kSeabedDepth = -70.0f;

struct LandSample {
    float mask = -1e9f;  // signed coast distance, positive inland
    float elev = 0.0f;   // interior elevation
    float cliff = 0.0f;  // 0 = beach, 1 = cliff
};

// Applies the coastal profile to an island sample and returns the final height.
float coastProfile(const LandSample& s) {
    if (s.mask < 0.0f) {
        // Gentle shelf everywhere; cliffs drop off quickly close to the shore.
        float depth = s.mask * 0.09f - s.cliff * 14.0f * (1.0f - std::exp(s.mask / 25.0f));
        return maxf(kSeabedDepth, depth);
    }
    float t = smoothstep(lerpf(25.0f, 2.0f, s.cliff), lerpf(260.0f, 38.0f, s.cliff), s.mask);
    float beach = minf(s.mask * 0.045f, 2.2f);
    return lerpf(beach, maxf(s.elev, 2.6f), t);
}

LandSample homeIsland(float e, float n, int oct) {
    static const Ellipse mainBody{-350.0f, -500.0f, 2500.0f, 1666.4f, 0.0f};
    static const Ellipse eastHead{1050.0f, 950.0f, 520.0f, 720.0f, -0.25f};
    static const Ellipse westArm{-2350.0f, 1900.0f, 600.0f, 1500.0f, 0.0f};
    LandSample s;
    float m = smoothMax(ellipseMask(e, n, mainBody), ellipseMask(e, n, eastHead), 120.0f);
    m = smoothMax(m, ellipseMask(e, n, westArm), 150.0f);
    // Straight quay front of the harbor town.
    float quay = minf(minf(-1790.0f - e, e + 2300.0f), minf(n - 2290.0f, 2910.0f - n));
    m = smoothMax(m, quay, 20.0f);
    s.mask = m;
    if (m < -800.0f) return s;
    float fade = smoothstep(-420.0f, -250.0f, m);
    if (fade <= 0.0f) return s;
    // Coastline irregularity, damped in the takeoff corridor, along the harbor front and at the lighthouse.
    float corridor = softBox(e, -450.0f, 450.0f, 250.0f) * softBox(n, 700.0f, 1700.0f, 220.0f);
    float harborFront = softBox(e, -2150.0f, -1500.0f, 150.0f) * softBox(n, 2150.0f, 3050.0f, 150.0f);
    float dLight = std::sqrt(sqr(e - 1150.0f) + sqr(n - 1450.0f));
    float headDamp = 1.0f - 0.85f * smoothstep(620.0f, 240.0f, dLight);
    float damp = (1.0f - corridor) * (1.0f - harborFront) * headDamp;
    float coast = fbm2(e / 1000.0f, n / 1000.0f, 4, 2.0f, 0.5f, kSeedCoast) * 235.0f +
                  fbm2(e / 210.0f, n / 210.0f, oct > 3 ? 3 : 2, 2.0f, 0.5f, kSeedCoast + 7u) * 40.0f;
    m += coast * damp * fade;
    s.mask = m;

    float town = softBox(e, -2090.0f, -1700.0f, 90.0f) * softBox(n, 2260.0f, 2940.0f, 90.0f);
    // Cliffs around the outer side of East Head, beaches elsewhere with a little variation.
    float headCoast = bump2((e - 1210.0f) / 520.0f, (n - 1420.0f) / 520.0f);
    float cliff = smoothstep(0.25f, 0.7f, headCoast) * 0.95f;
    cliff = maxf(cliff, 0.08f + 0.4f * smoothstep(0.1f, 0.6f, fbm2(e / 800.0f, n / 800.0f, 2, 2.0f, 0.5f, kSeedCoast + 31u)) * (1.0f - corridor) * (1.0f - harborFront));
    s.cliff = lerpf(cliff, 0.75f, town) * fade;
    if (m < -2.0f) return s;

    float rolling = fbm2(e / 700.0f, n / 700.0f, 4, 2.0f, 0.5f, kSeedElev);
    float small = fbm2(e / 150.0f, n / 150.0f, oct > 3 ? 3 : 1, 2.0f, 0.5f, kSeedDetail);
    float elev = 14.0f + 10.0f * rolling + 3.0f * small;
    // South-west hill mass.
    float hill = bump2((e + 1500.0f) / 950.0f, (n + 1250.0f) / 800.0f);
    elev += hill * (95.0f + 22.0f * rolling) + hill * ridged2(e / 300.0f, n / 300.0f, 3, 2.0f, 0.5f, kSeedRidge) * 24.0f;
    // Spine of the harbor peninsula.
    float spine = std::exp(-sqr((e + 2420.0f) / 300.0f)) * smoothstep(300.0f, 900.0f, n) * (1.0f - smoothstep(2900.0f, 3400.0f, n));
    elev += spine * (34.0f + 8.0f * rolling);
    // East Head plateau.
    float head = bump2((e - 1090.0f) / 420.0f, (n - 1280.0f) / 560.0f);
    head = smoothstep(0.18f, 0.75f, head);
    elev = lerpf(elev, 59.0f + 4.0f * small + 3.0f * rolling, head);
    // Lighthouse and keeper's house pads.
    elev = lerpf(elev, 62.0f, smoothstep(70.0f, 24.0f, dLight));
    float dKeeper = std::sqrt(sqr(e - 1102.0f) + sqr(n - 1408.0f));
    elev = lerpf(elev, 61.6f, smoothstep(34.0f, 14.0f, dKeeper) * (1.0f - smoothstep(70.0f, 24.0f, dLight)));
    // Harbor town shelf.
    elev = lerpf(elev, 3.0f, town);
    // Airfield plateau.
    float field = softBox(e, -300.0f, 240.0f, 150.0f) * softBox(n, -880.0f, 880.0f, 150.0f);
    elev = lerpf(elev, kRunwayAltitude, field);
    // Drainage ditches east of the strip.
    float ditch = 0.0f;
    for (float de : {78.0f, 150.0f}) {
        float d = absf(e - de);
        ditch = maxf(ditch, (1.0f - smoothstep(0.0f, 5.0f, d)) * softBox(n, -700.0f, 700.0f, 30.0f));
    }
    elev -= ditch * 0.9f;
    s.elev = elev;
    return s;
}

LandSample northIsland(float e, float n, int oct) {
    static const Ellipse body{350.0f, 6300.0f, 1900.0f, 1350.0f, 0.0f};
    static const Ellipse westLobe{-900.0f, 6500.0f, 800.0f, 900.0f, 0.2f};
    static const Ellipse southEast{1300.0f, 5650.0f, 800.0f, 650.0f, -0.3f};
    static const Ellipse coveSouth{420.0f, 4930.0f, 330.0f, 300.0f, 0.0f};
    static const Ellipse coveNorth{-150.0f, 7760.0f, 420.0f, 300.0f, 0.3f};
    static const Ellipse coveWest{-1820.0f, 5950.0f, 330.0f, 380.0f, 0.0f};
    LandSample s;
    float m = smoothMax(ellipseMask(e, n, body), ellipseMask(e, n, westLobe), 200.0f);
    m = smoothMax(m, ellipseMask(e, n, southEast), 200.0f);
    m = smoothMin(m, -ellipseMask(e, n, coveSouth), 90.0f);
    m = smoothMin(m, -ellipseMask(e, n, coveNorth), 90.0f);
    m = smoothMin(m, -ellipseMask(e, n, coveWest), 90.0f);
    s.mask = m;
    if (m < -800.0f) return s;
    float fade = smoothstep(-450.0f, -280.0f, m);
    if (fade <= 0.0f) return s;
    float coast = fbm2(e / 900.0f + 40.0f, n / 900.0f, 4, 2.0f, 0.5f, kSeedCoast + 101u) * 250.0f +
                  fbm2(e / 200.0f, n / 200.0f + 11.0f, oct > 3 ? 3 : 2, 2.0f, 0.5f, kSeedCoast + 107u) * 42.0f;
    m += coast * fade;
    s.mask = m;
    float eastCoast = smoothstep(1500.0f, 1900.0f, e);
    s.cliff = fade * maxf(0.75f * eastCoast, 0.04f + 0.3f * smoothstep(0.15f, 0.6f, fbm2(e / 700.0f, n / 700.0f, 2, 2.0f, 0.5f, kSeedCoast + 131u)) * smoothstep(6600.0f, 7200.0f, n));
    if (m < -2.0f) return s;

    float rolling = fbm2(e / 600.0f, n / 600.0f, 4, 2.0f, 0.5f, kSeedElev + 201u);
    float small = fbm2(e / 150.0f, n / 150.0f, oct > 3 ? 3 : 1, 2.0f, 0.5f, kSeedDetail + 203u);
    float valley = 22.0f + 11.0f * rolling + 3.0f * small;
    // Eastern ridge.
    float ridgeLine = 1480.0f + 140.0f * std::sin((n - 6300.0f) / 650.0f);
    float along = std::pow(cosBump((n - 6350.0f) / 1150.0f), 0.8f);
    float ridge = 385.0f * std::exp(-sqr((e - ridgeLine) / 430.0f)) * along * (0.82f + 0.18f * rolling);
    float gullies = ridged2(e / 260.0f, n / 260.0f, oct > 3 ? 4 : 2, 2.0f, 0.5f, kSeedRidge + 211u);
    ridge += (gullies - 0.5f) * 60.0f * saturate(ridge / 200.0f);
    float nwHill = 110.0f * bump2((e + 750.0f) / 520.0f, (n - 7050.0f) / 420.0f) * (0.85f + 0.3f * rolling);
    s.elev = valley + maxf(0.0f, ridge) + nwHill;
    return s;
}

struct Islet {
    Ellipse shape;
    float peak, cliff, noiseAmp;
    bool mountainous;
};

// Small islets inside the fine region and the large outer islands that form the horizon silhouettes.
const Islet kIslets[] = {
    {{5100.0f, 2800.0f, 320.0f, 240.0f, 0.3f}, 34.0f, 0.6f, 60.0f, false},
    {{-4300.0f, 6000.0f, 280.0f, 380.0f, -0.2f}, 48.0f, 0.5f, 70.0f, false},
    {{3700.0f, -1700.0f, 260.0f, 200.0f, 0.5f}, 27.0f, 0.4f, 55.0f, false},
    {{1425.0f, 1765.0f, 34.0f, 26.0f, 0.4f}, 13.0f, 1.0f, 0.0f, false},
    {{1512.0f, 1660.0f, 26.0f, 22.0f, 0.0f}, 9.0f, 1.0f, 0.0f, false},
    {{1345.0f, 1815.0f, 18.0f, 20.0f, 0.0f}, 6.0f, 1.0f, 0.0f, false},
    {{15000.0f, 17500.0f, 7000.0f, 4500.0f, 0.35f}, 950.0f, 0.35f, 500.0f, true},
    {{-3000.0f, 24500.0f, 9000.0f, 3000.0f, -0.1f}, 700.0f, 0.3f, 450.0f, true},
    {{-17500.0f, 13500.0f, 4000.0f, 6000.0f, 0.2f}, 820.0f, 0.35f, 450.0f, true},
    {{-21500.0f, -2000.0f, 3500.0f, 7000.0f, -0.15f}, 600.0f, 0.3f, 400.0f, true},
    {{-12500.0f, -15500.0f, 5000.0f, 3000.0f, 0.4f}, 520.0f, 0.3f, 380.0f, true},
    {{4000.0f, -19500.0f, 8000.0f, 3000.0f, 0.1f}, 650.0f, 0.3f, 420.0f, true},
    {{20500.0f, 2000.0f, 3000.0f, 6500.0f, -0.2f}, 780.0f, 0.35f, 420.0f, true},
    {{9500.0f, -9500.0f, 900.0f, 1300.0f, 0.6f}, 160.0f, 0.5f, 120.0f, true},
    {{-9800.0f, 9200.0f, 1100.0f, 800.0f, -0.4f}, 190.0f, 0.5f, 120.0f, true},
};

LandSample isletSample(float e, float n, const Islet& is, int index, int oct) {
    LandSample s;
    float m = ellipseMask(e, n, is.shape);
    s.mask = m;
    float far = is.noiseAmp * 1.5f + 300.0f;
    if (m < -far) return s;
    float fade = smoothstep(-far, -(is.noiseAmp + 60.0f), m);
    uint32_t seed = kSeedCoast + 500u + static_cast<uint32_t>(index) * 37u;
    if (is.noiseAmp > 0.0f) {
        float wave = is.mountainous ? 3000.0f : 260.0f;
        m += fbm2(e / wave, n / wave, 4, 2.0f, 0.5f, seed) * is.noiseAmp * fade;
    }
    s.mask = m;
    s.cliff = is.cliff * fade;
    if (m < -2.0f) return s;
    if (is.mountainous) {
        float inner = smoothstep(0.0f, minf(is.shape.re, is.shape.rn) * 0.55f, m);
        float r = ridged2(e / 2600.0f, n / 2600.0f, oct > 3 ? 5 : 4, 2.0f, 0.5f, seed + 3u);
        float b = fbm2(e / 5000.0f, n / 5000.0f, 3, 2.0f, 0.5f, seed + 5u);
        s.elev = 18.0f + is.peak * inner * (0.30f + 0.70f * r) * (0.8f + 0.25f * b);
    } else {
        float inner = smoothstep(0.0f, minf(is.shape.re, is.shape.rn) * 0.6f, m);
        s.elev = 2.0f + is.peak * inner * (0.75f + 0.25f * fbm2(e / 90.0f, n / 90.0f, 3, 2.0f, 0.5f, seed + 9u));
    }
    return s;
}

} // namespace

float World::designHeight(float east, float north, int detailOctaves) {
    float h = kSeabedDepth;
    {
        LandSample s = homeIsland(east, north, detailOctaves);
        if (s.mask > -780.0f) h = maxf(h, coastProfile(s));
    }
    {
        LandSample s = northIsland(east, north, detailOctaves);
        if (s.mask > -780.0f) h = maxf(h, coastProfile(s));
    }
    int index = 0;
    for (const Islet& is : kIslets) {
        LandSample s = isletSample(east, north, is, index, detailOctaves);
        if (s.mask > -780.0f) h = maxf(h, coastProfile(s));
        ++index;
    }
    return h;
}

// =================================================================================================
// Generation
// =================================================================================================
void World::generate() {
    double t0 = nowSeconds();
    m_paved.clear();
    auto addPaved = [&](float e0, float e1, float n0, float n1, PavedKind kind) {
        PavedRect r;
        r.cx = (e0 + e1) * 0.5f;
        r.cz = -(n0 + n1) * 0.5f;
        r.hx = (e1 - e0) * 0.5f;
        r.hz = (n1 - n0) * 0.5f;
        r.kind = kind;
        m_paved.push_back(r);
    };
    addPaved(-kRunwayHalfWidth, kRunwayHalfWidth, -kRunwayHalfLength, kRunwayHalfLength, PavedKind::Runway);
    addPaved(-190.0f, -95.0f, -520.0f, -170.0f, PavedKind::Apron);
    addPaved(-80.0f, -64.0f, -715.0f, 108.0f, PavedKind::Taxiway);   // parallel taxiway
    addPaved(-80.0f, -22.0f, -708.0f, -692.0f, PavedKind::Taxiway);  // south connector
    addPaved(-95.0f, -22.0f, -338.0f, -322.0f, PavedKind::Taxiway);  // apron connector
    addPaved(-64.0f, -22.0f, 92.0f, 108.0f, PavedKind::Taxiway);     // north connector
    addPaved(-240.0f, -190.0f, -500.0f, -280.0f, PavedKind::Apron);  // hangar forecourt

    buildHeightFields();
    buildScenery();
    buildFeatureMap();
    buildTrees();
    buildShadowMaps();
    buildClouds();
    buildColliderGrid();
    m_generated = true;
    m_generationSeconds = static_cast<float>(nowSeconds() - t0);
}

void World::buildHeightFields() {
    m_fine.size = kFineSize;
    m_fine.cell = kFineCell;
    float fineExtent = kFineCell * static_cast<float>(kFineSize - 1);
    m_fine.originX = kFineCenterEast - fineExtent * 0.5f;
    m_fine.originZ = -kFineCenterNorth - fineExtent * 0.5f;
    m_fine.data.assign(static_cast<size_t>(kFineSize) * kFineSize, kSeabedDepth);

    m_coarse.size = kCoarseSize;
    m_coarse.cell = kCoarseCell;
    float coarseExtent = kCoarseCell * static_cast<float>(kCoarseSize - 1);
    m_coarse.originX = kFineCenterEast - coarseExtent * 0.5f;
    m_coarse.originZ = -kFineCenterNorth - coarseExtent * 0.5f;
    m_coarse.data.assign(static_cast<size_t>(kCoarseSize) * kCoarseSize, kSeabedDepth);

    parallelFor(kFineSize, [&](int begin, int end) {
        for (int iz = begin; iz < end; ++iz) {
            float z = m_fine.originZ + static_cast<float>(iz) * kFineCell;
            for (int ix = 0; ix < kFineSize; ++ix) {
                float x = m_fine.originX + static_cast<float>(ix) * kFineCell;
                m_fine.at(ix, iz) = designHeight(x, -z, 4);
            }
        }
    });
    parallelFor(kCoarseSize, [&](int begin, int end) {
        for (int iz = begin; iz < end; ++iz) {
            float z = m_coarse.originZ + static_cast<float>(iz) * kCoarseCell;
            for (int ix = 0; ix < kCoarseSize; ++ix) {
                float x = m_coarse.originX + static_cast<float>(ix) * kCoarseCell;
                m_coarse.at(ix, iz) = designHeight(x, -z, 3);
            }
        }
    });

    // Normalize the North Island ridge so that its summit is exactly 420 m.
    const float e0 = -2100.0f, e1 = 2700.0f, n0 = 4500.0f, n1 = 8100.0f;
    float peak = 0.0f;
    for (int iz = 0; iz < kFineSize; ++iz) {
        float n = -(m_fine.originZ + static_cast<float>(iz) * kFineCell);
        if (n < n0 || n > n1) continue;
        for (int ix = 0; ix < kFineSize; ++ix) {
            float e = m_fine.originX + static_cast<float>(ix) * kFineCell;
            if (e < e0 || e > e1) continue;
            peak = maxf(peak, m_fine.at(ix, iz));
        }
    }
    const float knee = 40.0f, target = 420.0f;
    float scale = peak > knee + 1.0f ? (target - knee) / (peak - knee) : 1.0f;
    auto rescale = [&](HeightField& hf) {
        for (int iz = 0; iz < hf.size; ++iz) {
            float n = -(hf.originZ + static_cast<float>(iz) * hf.cell);
            if (n < n0 || n > n1) continue;
            for (int ix = 0; ix < hf.size; ++ix) {
                float e = hf.originX + static_cast<float>(ix) * hf.cell;
                if (e < e0 || e > e1) continue;
                float& h = hf.at(ix, iz);
                if (h > knee) h = knee + (h - knee) * scale;
            }
        }
    };
    rescale(m_fine);
    rescale(m_coarse);
    m_northIslandPeak = peak > knee + 1.0f ? target : peak;

    // Quantize exactly like the GPU textures so that physics and rendering agree.
    for (float& h : m_fine.data) h = decodeHeight(encodeHeight(h));
    for (float& h : m_coarse.data) h = decodeHeight(encodeHeight(h));
    // The airfield plateau must be exactly at runway altitude after quantization.
    for (int iz = 0; iz < kFineSize; ++iz) {
        float n = -(m_fine.originZ + static_cast<float>(iz) * kFineCell);
        if (n < -884.0f || n > 884.0f) continue;
        for (int ix = 0; ix < kFineSize; ++ix) {
            float e = m_fine.originX + static_cast<float>(ix) * kFineCell;
            if (e < -304.0f || e > 244.0f) continue;
            float& h = m_fine.at(ix, iz);
            if (absf(h - kRunwayAltitude) < 0.05f) h = kRunwayAltitude;
        }
    }
}

float World::height(float x, float z) const {
    const float blend = 96.0f;
    if (m_fine.contains(x, z, 0.0f)) {
        float fineH = m_fine.sample(x, z);
        float border = minf(minf(x - m_fine.originX, m_fine.originX + m_fine.extent() - x),
                            minf(z - m_fine.originZ, m_fine.originZ + m_fine.extent() - z));
        if (border >= blend) return fineH;
        float w = border / blend;
        return lerpf(m_coarse.sample(x, z), fineH, w);
    }
    if (m_coarse.contains(x, z, 0.0f)) return m_coarse.sample(x, z);
    return kSeabedDepth;
}

Vec3 World::normal(float x, float z) const {
    const float d = 2.0f;
    float hl = height(x - d, z), hr = height(x + d, z);
    float hd = height(x, z - d), hu = height(x, z + d);
    return normalize(Vec3{hl - hr, 2.0f * d, hd - hu});
}

bool World::onRunway(float x, float z) const {
    return absf(x) <= kRunwayHalfWidth && absf(z) <= kRunwayHalfLength;
}

SurfaceType World::surfaceAt(float x, float z) const {
    float h = height(x, z);
    if (h <= 0.0f) return SurfaceType::Water;
    for (const PavedRect& r : m_paved) {
        if (absf(x - r.cx) <= r.hx && absf(z - r.cz) <= r.hz)
            return r.kind == PavedKind::Runway ? SurfaceType::Runway : SurfaceType::Paved;
    }
    Vec3 n = normal(x, z);
    if (n.y < 0.78f) return SurfaceType::Rock;
    if (h < 2.2f) return SurfaceType::Sand;
    return SurfaceType::Grass;
}

bool World::segmentHitsSurface(Vec3 p0, Vec3 p1, float& t, bool& water) const {
    Vec3 d = p1 - p0;
    float len = length(d);
    float lowest = minf(p0.y, p1.y);
    if (lowest > 1030.0f) return false;
    int steps = static_cast<int>(len / 6.0f) + 1;
    if (steps > 400) steps = 400;
    float prevT = 0.0f;
    if (p0.y - surfaceHeight(p0.x, p0.z) <= 0.0f) {
        t = 0.0f;
        water = height(p0.x, p0.z) <= 0.0f;
        return true;
    }
    for (int i = 1; i <= steps; ++i) {
        float ti = static_cast<float>(i) / static_cast<float>(steps);
        Vec3 p = p0 + d * ti;
        float clear = p.y - surfaceHeight(p.x, p.z);
        if (clear <= 0.0f) {
            // Refine by bisection between the last clear sample and this one.
            float a = prevT, b = ti;
            for (int k = 0; k < 10; ++k) {
                float mid = 0.5f * (a + b);
                Vec3 pm = p0 + d * mid;
                if (pm.y - surfaceHeight(pm.x, pm.z) > 0.0f) a = mid; else b = mid;
            }
            t = b;
            Vec3 hit = p0 + d * b;
            water = height(hit.x, hit.z) <= 0.0f;
            return true;
        }
        prevT = ti;
    }
    return false;
}

bool World::terrainLineOfSight(Vec3 a, Vec3 b) const {
    Vec3 d = b - a;
    float len = length(d);
    if (minf(a.y, b.y) > 1030.0f) return true;
    // Sample spacing: 40 m for long sight lines (aircraft looking for each other), finer for short ones
    // (blast shielding within a few meters) so that a narrow ridge crest is not stepped over.
    float spacing = clampf(len / 8.0f, 1.0f, 40.0f);
    int steps = static_cast<int>(len / spacing) + 1;
    if (steps > 300) steps = 300;
    for (int i = 1; i < steps; ++i) {
        float ti = static_cast<float>(i) / static_cast<float>(steps);
        Vec3 p = a + d * ti;
        if (p.y < 1030.0f && p.y < height(p.x, p.z)) return false;
    }
    return true;
}

float World::maxHeightAlong(Vec3 from, Vec3 dir, float distance, int steps) const {
    float best = surfaceHeight(from.x, from.z);
    for (int i = 1; i <= steps; ++i) {
        float s = distance * static_cast<float>(i) / static_cast<float>(steps);
        best = maxf(best, surfaceHeight(from.x + dir.x * s, from.z + dir.z * s));
    }
    return best;
}

// =================================================================================================
// Static colliders
// =================================================================================================
void World::addCollider(const SceneryItem& item, Vec3 localCenter, Vec3 half) {
    BoxCollider c;
    float s = std::sin(item.yaw), co = std::cos(item.yaw);
    // Rotation about +Y: x' = x cos + z sin, z' = -x sin + z cos.
    Vec3 off{localCenter.x * co + localCenter.z * s, localCenter.y, -localCenter.x * s + localCenter.z * co};
    c.center = item.pos + off;
    c.half = half;
    c.sinYaw = s;
    c.cosYaw = co;
    c.kind = item.kind;
    m_colliders.push_back(c);
}

void World::buildColliderGrid() {
    m_gridCell = 128.0f;
    m_gridOriginX = m_fine.originX;
    m_gridOriginZ = m_fine.originZ;
    m_gridW = static_cast<int>(m_fine.extent() / m_gridCell) + 1;
    m_gridH = m_gridW;
    m_gridCells.assign(static_cast<size_t>(m_gridW) * static_cast<size_t>(m_gridH), {});
    for (size_t i = 0; i < m_colliders.size(); ++i) {
        const BoxCollider& c = m_colliders[i];
        float r = std::sqrt(c.half.x * c.half.x + c.half.z * c.half.z);
        int x0 = clampi(static_cast<int>((c.center.x - r - m_gridOriginX) / m_gridCell), 0, m_gridW - 1);
        int x1 = clampi(static_cast<int>((c.center.x + r - m_gridOriginX) / m_gridCell), 0, m_gridW - 1);
        int z0 = clampi(static_cast<int>((c.center.z - r - m_gridOriginZ) / m_gridCell), 0, m_gridH - 1);
        int z1 = clampi(static_cast<int>((c.center.z + r - m_gridOriginZ) / m_gridCell), 0, m_gridH - 1);
        for (int z = z0; z <= z1; ++z)
            for (int x = x0; x <= x1; ++x)
                m_gridCells[static_cast<size_t>(z) * static_cast<size_t>(m_gridW) + static_cast<size_t>(x)].push_back(static_cast<uint16_t>(i));
    }
}

static inline Vec3 toColliderLocal(const BoxCollider& c, Vec3 p) {
    Vec3 d = p - c.center;
    // Inverse of the yaw rotation.
    return {d.x * c.cosYaw - d.z * c.sinYaw, d.y, d.x * c.sinYaw + d.z * c.cosYaw};
}

static inline Vec3 fromColliderLocalDir(const BoxCollider& c, Vec3 d) {
    return {d.x * c.cosYaw + d.z * c.sinYaw, d.y, -d.x * c.sinYaw + d.z * c.cosYaw};
}

bool World::segmentHitsCollider(Vec3 p0, Vec3 p1, float& t, Vec3& normal, const BoxCollider** hit) const {
    if (m_gridCells.empty()) return false;
    if (minf(p0.y, p1.y) > 120.0f) return false; // nothing man-made is taller than this
    float minX = minf(p0.x, p1.x), maxX = maxf(p0.x, p1.x);
    float minZ = minf(p0.z, p1.z), maxZ = maxf(p0.z, p1.z);
    int x0 = static_cast<int>(std::floor((minX - m_gridOriginX) / m_gridCell));
    int x1 = static_cast<int>(std::floor((maxX - m_gridOriginX) / m_gridCell));
    int z0 = static_cast<int>(std::floor((minZ - m_gridOriginZ) / m_gridCell));
    int z1 = static_cast<int>(std::floor((maxZ - m_gridOriginZ) / m_gridCell));
    if (x1 < 0 || z1 < 0 || x0 >= m_gridW || z0 >= m_gridH) return false;
    x0 = clampi(x0, 0, m_gridW - 1); x1 = clampi(x1, 0, m_gridW - 1);
    z0 = clampi(z0, 0, m_gridH - 1); z1 = clampi(z1, 0, m_gridH - 1);
    bool found = false;
    float bestT = 2.0f;
    for (int z = z0; z <= z1; ++z) {
        for (int x = x0; x <= x1; ++x) {
            const auto& cell = m_gridCells[static_cast<size_t>(z) * static_cast<size_t>(m_gridW) + static_cast<size_t>(x)];
            for (uint16_t idx : cell) {
                const BoxCollider& c = m_colliders[idx];
                float th;
                Vec3 nl;
                if (segmentVsBox(toColliderLocal(c, p0), toColliderLocal(c, p1), c.half, th, nl) && th < bestT) {
                    bestT = th;
                    normal = fromColliderLocalDir(c, nl);
                    if (hit) *hit = &c;
                    found = true;
                }
            }
        }
    }
    if (found) t = bestT;
    return found;
}

bool World::pointInsideCollider(Vec3 p, const BoxCollider** hit) const {
    if (m_gridCells.empty() || p.y > 120.0f) return false;
    int x = static_cast<int>(std::floor((p.x - m_gridOriginX) / m_gridCell));
    int z = static_cast<int>(std::floor((p.z - m_gridOriginZ) / m_gridCell));
    if (x < 0 || z < 0 || x >= m_gridW || z >= m_gridH) return false;
    const auto& cell = m_gridCells[static_cast<size_t>(z) * static_cast<size_t>(m_gridW) + static_cast<size_t>(x)];
    for (uint16_t idx : cell) {
        const BoxCollider& c = m_colliders[idx];
        Vec3 l = toColliderLocal(c, p);
        if (absf(l.x) <= c.half.x && absf(l.y) <= c.half.y && absf(l.z) <= c.half.z) {
            if (hit) *hit = &c;
            return true;
        }
    }
    return false;
}

// =================================================================================================
// Terrain shadow sweep. For a fixed sun the height of the terrain shadow volume above every cell
// is propagated column by column away from the sun; a surface point is in terrain shadow when it
// lies below the stored height. This is a scanline propagation over the height field, not ray casting.
// =================================================================================================
static void sweepShadow(const HeightField& hf, std::vector<float>& out) {
    Vec3 sun = sunDirection();
    // Horizontal direction the shadows travel (away from the sun).
    float dx = -sun.x, dz = -sun.z;
    float hl = std::sqrt(dx * dx + dz * dz);
    dx /= hl; dz /= hl;
    float drop = sun.y / hl; // shadow height lost per meter of horizontal travel
    int n = hf.size;
    out.assign(static_cast<size_t>(n) * static_cast<size_t>(n), -1000.0f);
    // The sun azimuth makes |dx| the dominant component, so columns can be processed in X order.
    bool forward = dx > 0.0f;
    float stepLen = hf.cell / absf(dx);    // travel distance between consecutive columns
    float zShift = dz / absf(dx);          // row offset (in cells) of the source sample in the previous column
    for (int k = 0; k < n; ++k) {
        int ix = forward ? k : n - 1 - k;
        int prev = forward ? ix - 1 : ix + 1;
        for (int iz = 0; iz < n; ++iz) {
            float h = hf.at(ix, iz);
            float s = h;
            if (prev >= 0 && prev < n) {
                float srcZ = static_cast<float>(iz) - zShift;
                int z0 = static_cast<int>(std::floor(srcZ));
                float tz = srcZ - static_cast<float>(z0);
                int za = clampi(z0, 0, n - 1), zb = clampi(z0 + 1, 0, n - 1);
                float prevS = lerpf(out[static_cast<size_t>(za) * static_cast<size_t>(n) + static_cast<size_t>(prev)],
                                    out[static_cast<size_t>(zb) * static_cast<size_t>(n) + static_cast<size_t>(prev)], tz);
                s = maxf(h, prevS - stepLen * drop);
            }
            out[static_cast<size_t>(iz) * static_cast<size_t>(n) + static_cast<size_t>(ix)] = s;
        }
    }
}

void World::buildShadowMaps() {
    sweepShadow(m_fine, m_fineShadow);
    sweepShadow(m_coarse, m_coarseShadow);
}

// =================================================================================================
// Clouds
// =================================================================================================
void World::buildClouds() {
    m_cloudCells.clear();
    Rng rng(kWorldSeed ^ 0xC10D5u);
    // Fair-weather cumulus: one condensation level for the whole sky (bases near 780 m), flat bases, and a
    // depth that grows with the size of the cluster: nominal tops from about 1,420 m to 2,080 m.
    const float kBase = 780.0f;
    auto addCell = [&](float e, float n, float radius, float depth, float density) {
        CloudCell c;
        c.x = e; c.z = -n; c.radius = radius;
        c.base = kBase + rng.range(-15.0f, 15.0f);
        c.top = minf(kCloudTopMax - 60.0f, c.base + depth);
        c.density = density;
        m_cloudCells.push_back(c);
    };
    // Prominent bank west of the channel.
    addCell(-4300.0f, 3300.0f, 1500.0f, 1250.0f, 1.0f);
    addCell(-5300.0f, 4200.0f, 1250.0f, 1050.0f, 1.0f);
    addCell(-3700.0f, 4500.0f, 1050.0f, 900.0f, 0.95f);
    addCell(-5600.0f, 2500.0f, 1150.0f, 980.0f, 0.95f);
    addCell(-6700.0f, 3500.0f, 1300.0f, 1150.0f, 1.0f);
    // Second bank over the eastern ridge of North Island.
    addCell(1750.0f, 6650.0f, 1300.0f, 1150.0f, 1.0f);
    addCell(2700.0f, 7400.0f, 1100.0f, 950.0f, 0.95f);
    addCell(2500.0f, 5900.0f, 900.0f, 760.0f, 0.9f);
    addCell(1100.0f, 7700.0f, 1000.0f, 880.0f, 0.95f);
    // A few large towers behind North Island, visible from the runway.
    addCell(-600.0f, 9300.0f, 1400.0f, 1300.0f, 1.0f);
    addCell(600.0f, 11200.0f, 1500.0f, 1280.0f, 1.0f);
    addCell(-2600.0f, 10800.0f, 1200.0f, 1050.0f, 0.95f);

    // Isolated cumulus over the channel between the islands (outside the opening above the airfield).
    addCell(760.0f, 2520.0f, 620.0f, 700.0f, 0.95f);
    addCell(-520.0f, 3650.0f, 680.0f, 730.0f, 0.95f);
    addCell(1650.0f, 3900.0f, 720.0f, 780.0f, 1.0f);
    addCell(-1250.0f, 4750.0f, 600.0f, 670.0f, 0.9f);
    addCell(2450.0f, 2350.0f, 650.0f, 700.0f, 0.95f);
    addCell(150.0f, 5450.0f, 700.0f, 800.0f, 1.0f);

    auto inOpening = [](float e, float n, float radius) {
        // Clear opening over the home airfield, extended upwind (north) so that drift keeps it clear.
        float u = (e - 0.0f) / (2300.0f + radius), v = (n - 700.0f) / (3200.0f + radius);
        return u * u + v * v < 1.0f;
    };
    const float half = kWeatherExtent * 0.5f;
    // Incremental coverage estimate on a coarse grid over the weather tile.
    const int g = 128;
    std::vector<uint8_t> covered(static_cast<size_t>(g) * g, 0);
    int coveredCount = 0;
    auto markCell = [&](const CloudCell& c) {
        float cellSize = kWeatherExtent / static_cast<float>(g);
        float r = c.radius * 0.85f;
        int span = static_cast<int>(r / cellSize) + 1;
        float fx = (c.x + half) / cellSize, fz = (c.z + kPatrolCenterNorth + half) / cellSize;
        int cx = static_cast<int>(std::floor(fx)), cz = static_cast<int>(std::floor(fz));
        for (int dz = -span; dz <= span; ++dz) {
            for (int dx = -span; dx <= span; ++dx) {
                float px = (static_cast<float>(cx + dx) + 0.5f) * cellSize - half;
                float pz = (static_cast<float>(cz + dz) + 0.5f) * cellSize - half - kPatrolCenterNorth;
                if (sqr(px - c.x) + sqr(pz - c.z) > r * r) continue;
                int wx = (((cx + dx) % g) + g) % g, wz = (((cz + dz) % g) + g) % g;
                uint8_t& cell = covered[static_cast<size_t>(wz) * g + static_cast<size_t>(wx)];
                if (!cell) { cell = 1; ++coveredCount; }
            }
        }
    };
    for (const CloudCell& c : m_cloudCells) markCell(c);
    int guard = 0;
    while (static_cast<float>(coveredCount) / static_cast<float>(g * g) < 0.30f && guard < 6000) {
        ++guard;
        float e = rng.range(-half, half);
        float n = kPatrolCenterNorth + rng.range(-half, half);
        // Mostly small and medium cumulus, a few large ones.
        float pick = rng.next01();
        float radius = pick < 0.55f ? rng.range(420.0f, 720.0f) : (pick < 0.88f ? rng.range(720.0f, 1050.0f) : rng.range(1050.0f, 1400.0f));
        if (inOpening(e, n, radius)) continue;
        bool tooClose = false;
        for (const CloudCell& c : m_cloudCells) {
            float de = e - c.x, dn = n + c.z;
            if (de * de + dn * dn < sqr((c.radius + radius) * 0.62f)) { tooClose = true; break; }
        }
        if (tooClose) continue;
        float depth = clampf(radius * rng.range(0.74f, 0.98f), 640.0f, 1300.0f);
        addCell(e, n, radius, depth, rng.range(0.88f, 1.0f));
        markCell(m_cloudCells.back());
    }

    // Rasterize the cells into the tiling weather map. Every cell is a cluster of overlapping lobes of
    // different sizes and heights, which gives a cumulus its stepped, many-domed outline.
    m_weather.assign(static_cast<size_t>(kWeatherSize) * kWeatherSize * 4, 0);
    const float texel = kWeatherExtent / static_cast<float>(kWeatherSize);
    std::vector<float> cov(static_cast<size_t>(kWeatherSize) * kWeatherSize, 0.0f);
    std::vector<float> baseAcc(cov.size(), 0.0f), topAcc(cov.size(), 0.0f), wAcc(cov.size(), 0.0f);
    struct Lobe {
        float x, z, radius, top;
    };
    for (size_t ci = 0; ci < m_cloudCells.size(); ++ci) {
        const CloudCell& c = m_cloudCells[ci];
        Rng lr((static_cast<uint64_t>(kWorldSeed) << 20) ^ (static_cast<uint64_t>(ci) * 0x3C6EF372FE94F82Dull + 0x51ull));
        Lobe lobes[12];
        int lobeCount = clampi(4 + static_cast<int>(c.radius / 230.0f), 5, 11);
        float depth = c.top - c.base;
        lobes[0] = {c.x + lr.range(-0.12f, 0.12f) * c.radius, c.z + lr.range(-0.12f, 0.12f) * c.radius, c.radius * lr.range(0.50f, 0.62f), c.top};
        for (int k = 1; k < lobeCount; ++k) {
            float angle = (static_cast<float>(k) + lr.range(-0.35f, 0.35f)) * kTwoPi / static_cast<float>(lobeCount - 1);
            float dist = c.radius * lr.range(0.30f, 0.66f);
            float radius = c.radius * lr.range(0.26f, 0.46f);
            // Lobes near the rim are lower than the ones near the middle.
            float height = depth * clampf(lr.range(0.45f, 0.95f) - 0.35f * (dist / c.radius - 0.3f), 0.32f, 0.95f);
            lobes[k] = {c.x + std::cos(angle) * dist, c.z + std::sin(angle) * dist, radius, c.base + height};
        }
        float reach = c.radius * 1.25f;
        int span = static_cast<int>(reach / texel) + 2;
        float fx = (c.x + half) / texel, fz = (c.z + kPatrolCenterNorth + half) / texel;
        int cx = static_cast<int>(std::floor(fx)), cz = static_cast<int>(std::floor(fz));
        for (int dz = -span; dz <= span; ++dz) {
            for (int dx = -span; dx <= span; ++dx) {
                int tx = cx + dx, tz = cz + dz;
                float px = (static_cast<float>(tx) + 0.5f) * texel - half;
                float pz = (static_cast<float>(tz) + 0.5f) * texel - half - kPatrolCenterNorth;
                if (sqr(px - c.x) + sqr(pz - c.z) > reach * reach) continue;
                // Lumpy outline: perturb the lobe radii with low frequency noise.
                float lump = fbm2(px / 420.0f, pz / 420.0f, 3, 2.0f, 0.55f, kWorldSeed ^ 0xC0FFEEu);
                float best = 0.0f, topSum = 0.0f, weightSum = 0.0f;
                for (int k = 0; k < lobeCount; ++k) {
                    const Lobe& lobe = lobes[k];
                    float d = std::sqrt(sqr(px - lobe.x) + sqr(pz - lobe.z));
                    float r = lobe.radius * (1.0f + 0.28f * lump);
                    float v = 1.0f - smoothstep(r * 0.12f, r * 1.08f, d);
                    if (v <= 0.0f) continue;
                    best = maxf(best, v);
                    float wgt = v * v * v; // the nearest lobe decides the local cloud top
                    topSum += lobe.top * wgt;
                    weightSum += wgt;
                }
                float v = c.density * best;
                if (v <= 0.0f) continue;
                int wx = ((tx % kWeatherSize) + kWeatherSize) % kWeatherSize;
                int wz = ((tz % kWeatherSize) + kWeatherSize) % kWeatherSize;
                size_t idx = static_cast<size_t>(wz) * kWeatherSize + static_cast<size_t>(wx);
                cov[idx] = maxf(cov[idx], v);
                baseAcc[idx] += c.base * v;
                topAcc[idx] += (topSum / weightSum) * v;
                wAcc[idx] += v;
            }
        }
    }
    for (size_t i = 0; i < cov.size(); ++i) {
        float base = wAcc[i] > 0.0f ? baseAcc[i] / wAcc[i] : kBase;
        float top = wAcc[i] > 0.0f ? topAcc[i] / wAcc[i] : 1400.0f;
        m_weather[i * 4 + 0] = static_cast<uint8_t>(saturate(cov[i]) * 255.0f + 0.5f);
        m_weather[i * 4 + 1] = static_cast<uint8_t>(saturate((top - kCloudBaseMin) / (kCloudTopMax - kCloudBaseMin)) * 255.0f + 0.5f);
        m_weather[i * 4 + 2] = static_cast<uint8_t>(saturate((base - kCloudBaseMin) / (kCloudTopMax - kCloudBaseMin)) * 255.0f + 0.5f);
        m_weather[i * 4 + 3] = 255;
    }
}

WeatherSample World::weatherAt(float x, float z, float time) const {
    WeatherSample w;
    if (m_weather.empty()) return w;
    Vec3 wind = windVelocity();
    const float half = kWeatherExtent * 0.5f;
    float u = (x - wind.x * time + half) / kWeatherExtent;
    float v = (z - wind.z * time + kPatrolCenterNorth + half) / kWeatherExtent;
    float fx = u * static_cast<float>(kWeatherSize) - 0.5f, fz = v * static_cast<float>(kWeatherSize) - 0.5f;
    float flx = std::floor(fx), flz = std::floor(fz);
    float tx = fx - flx, tz = fz - flz;
    int x0 = static_cast<int>(flx), z0 = static_cast<int>(flz);
    auto wrap = [](int i) { return ((i % kWeatherSize) + kWeatherSize) % kWeatherSize; };
    int xa = wrap(x0), xb = wrap(x0 + 1), za = wrap(z0), zb = wrap(z0 + 1);
    auto texel = [&](int ix, int iz, int ch) {
        return static_cast<float>(m_weather[(static_cast<size_t>(iz) * kWeatherSize + static_cast<size_t>(ix)) * 4 + static_cast<size_t>(ch)]) * (1.0f / 255.0f);
    };
    auto bil = [&](int ch) {
        float a = lerpf(texel(xa, za, ch), texel(xb, za, ch), tx);
        float b = lerpf(texel(xa, zb, ch), texel(xb, zb, ch), tx);
        return lerpf(a, b, tz);
    };
    w.coverage = bil(0);
    w.top = kCloudBaseMin + bil(1) * (kCloudTopMax - kCloudBaseMin);
    w.base = kCloudBaseMin + bil(2) * (kCloudTopMax - kCloudBaseMin);
    return w;
}

float World::cloudDensity(Vec3 p, float time) const {
    if (p.y < kCloudBaseMin || p.y > kCloudTopMax) return 0.0f;
    WeatherSample w = weatherAt(p.x, p.z, time);
    if (w.coverage < 0.05f || p.y < w.base || p.y > w.top) return 0.0f;
    float hfrac = (p.y - w.base) / maxf(1.0f, w.top - w.base);
    // Flat base, rounded top: the coverage needed to be inside the cloud grows slowly with height at first
    // and steeply near the top, where it reaches the largest coverage value.
    float need = 0.20f + 0.80f * hfrac * hfrac * hfrac;
    float d = saturate((w.coverage - need) * 3.2f);
    return d * smoothstep(0.0f, 0.07f, hfrac);
}

float World::cloudOpticalDepth(Vec3 a, Vec3 b, float time) const {
    Vec3 d = b - a;
    float len = length(d);
    if (len < 1.0f) return 0.0f;
    if ((a.y < kCloudBaseMin && b.y < kCloudBaseMin) || (a.y > kCloudTopMax && b.y > kCloudTopMax)) return 0.0f;
    int steps = clampi(static_cast<int>(len / 60.0f) + 1, 4, 48);
    float stepLen = len / static_cast<float>(steps);
    const float sigma = 0.03f; // extinction per meter at full density (shared with the cloud shader)
    float tau = 0.0f;
    for (int i = 0; i < steps; ++i) {
        Vec3 p = a + d * ((static_cast<float>(i) + 0.5f) / static_cast<float>(steps));
        tau += cloudDensity(p, time) * sigma * stepLen;
        if (tau > 8.0f) break;
    }
    return tau;
}

bool World::canSee(Vec3 a, Vec3 b, float time, float maxOpticalDepth) const {
    if (!terrainLineOfSight(a, b)) return false;
    return cloudOpticalDepth(a, b, time) <= maxOpticalDepth;
}

} // namespace bw
