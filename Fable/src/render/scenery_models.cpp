// BREAKWATER - procedural scenery: airfield buildings, lighthouse, harbor, ship, boats, village and trees.
// Every structure is generated from primitives; surface detail is added per material in the shader.
#include "render/scenery_models.h"

#include <utility>
#include <algorithm>
#include <map>

#include "core/noise.h"

namespace bw {
namespace {

// Material codes stored in the vertex color alpha (see shaders/static.frag).
enum Mat : uint32_t {
    MatPaint = 0, MatCorrugated = 1, MatConcrete = 2, MatMasonry = 3, MatRoofTile = 4, MatWood = 5, MatWindows = 6, MatHull = 7,
    MatGlass = 8, MatRock = 9, MatLamp = 10, MatFabric = 11, MatRubber = 12, MatMetal = 13, MatIndustrial = 14, MatFoliage = 15
};

struct Sb {
    MeshBuilder b;
    Rng rng;
    Sb(MeshData& m, uint32_t seed) : b(m), rng(seed) {}
    void col(Vec3 c, Mat m = MatPaint) { b.color = packColor(c, m); }
    // Gable roof over a rectangle centered at the origin (ridge along Z).
    void gableRoof(float w, float d, float wallH, float roofH, float overhang, Vec3 roofColor, Vec3 wallColor, Mat wallMat) {
        float hw = w * 0.5f + overhang, hd = d * 0.5f + overhang;
        col(roofColor, MatRoofTile);
        float slope = std::sqrt(hw * hw + roofH * roofH);
        b.quadUv({-hw, wallH - overhang * roofH / (w * 0.5f), hd}, {0, wallH + roofH, hd}, {0, wallH + roofH, -hd}, {-hw, wallH - overhang * roofH / (w * 0.5f), -hd},
                 {0, 0}, {0, slope}, {2 * hd, slope}, {2 * hd, 0});
        b.quadUv({hw, wallH - overhang * roofH / (w * 0.5f), -hd}, {0, wallH + roofH, -hd}, {0, wallH + roofH, hd}, {hw, wallH - overhang * roofH / (w * 0.5f), hd},
                 {0, 0}, {0, slope}, {2 * hd, slope}, {2 * hd, 0});
        col(wallColor, wallMat);
        float gw = w * 0.5f, gd = d * 0.5f;
        b.tri({-gw, wallH, gd}, {gw, wallH, gd}, {0, wallH + roofH, gd});
        b.tri({gw, wallH, -gd}, {-gw, wallH, -gd}, {0, wallH + roofH, -gd});
    }
    void wheel(Vec3 c, float r, float halfW) {
        col({0.03f, 0.03f, 0.03f}, MatRubber);
        b.cylinder(c - Vec3{halfW, 0, 0}, c + Vec3{halfW, 0, 0}, r, r, 12, true, true);
        col({0.35f, 0.35f, 0.33f}, MatMetal);
        b.cylinder(c - Vec3{halfW + 0.01f, 0, 0}, c + Vec3{halfW + 0.01f, 0, 0}, r * 0.5f, r * 0.5f, 8, true, true);
    }
};

void buildHangar(Sb& s, const SceneryItem& it) {
    float w = it.size.x, h = it.size.y, d = it.size.z;
    float hw = w * 0.5f, hd = d * 0.5f, wallH = 5.5f;
    Vec3 shell = Vec3{0.36f, 0.40f, 0.36f} * (0.9f + 0.07f * static_cast<float>(it.variant % 3u));
    // Barrel roof (arch) along Z.
    const int segs = 20;
    s.col(shell, MatCorrugated);
    float arc = 0.0f;
    Vec3 prev{-hw, wallH, 0.0f};
    for (int i = 1; i <= segs; ++i) {
        float a = kPi * static_cast<float>(i) / static_cast<float>(segs);
        Vec3 cur{-hw * std::cos(a), wallH + (h - wallH) * std::sin(a), 0.0f};
        float len = length(cur - prev);
        s.b.quadUv({prev.x, prev.y, hd}, {cur.x, cur.y, hd}, {cur.x, cur.y, -hd}, {prev.x, prev.y, -hd}, {0, arc}, {0, arc + len}, {d, arc + len}, {d, arc});
        arc += len;
        prev = cur;
    }
    // Side walls.
    s.b.quadUv({-hw, 0, -hd}, {-hw, 0, hd}, {-hw, wallH, hd}, {-hw, wallH, -hd}, {0, 0}, {d, 0}, {d, wallH}, {0, wallH});
    s.b.quadUv({hw, 0, hd}, {hw, 0, -hd}, {hw, wallH, -hd}, {hw, wallH, hd}, {0, 0}, {d, 0}, {d, wallH}, {0, wallH});
    // End walls as fans under the arch; the front (-Z) has the door opening.
    for (int end = 0; end < 2; ++end) {
        float z = end == 0 ? -hd : hd;
        s.col(shell * 0.92f, MatCorrugated);
        Vec3 p0{-hw, wallH, z};
        for (int i = 1; i <= segs; ++i) {
            float a = kPi * static_cast<float>(i) / static_cast<float>(segs);
            Vec3 p1{-hw * std::cos(a), wallH + (h - wallH) * std::sin(a), z};
            if (end == 0) s.b.tri({0, wallH, z}, p1, p0);
            else s.b.tri({0, wallH, z}, p0, p1);
            p0 = p1;
        }
        if (end == 0) {
            // Wall beside the doors and the sliding doors themselves (one leaf half open).
            float doorHalf = hw * 0.78f;
            s.b.quadUv({-doorHalf, 0, z}, {-hw, 0, z}, {-hw, wallH, z}, {-doorHalf, wallH, z}, {0, 0}, {hw - doorHalf, 0}, {hw - doorHalf, wallH}, {0, wallH});
            s.b.quadUv({hw, 0, z}, {doorHalf, 0, z}, {doorHalf, wallH, z}, {hw, wallH, z}, {0, 0}, {hw - doorHalf, 0}, {hw - doorHalf, wallH}, {0, wallH});
            s.col({0.30f, 0.33f, 0.31f}, MatIndustrial);
            float open = (it.variant % 2u) ? 0.42f : 0.18f;
            s.b.quadUv({doorHalf * open, 0, z - 0.25f}, {-doorHalf, 0, z - 0.25f}, {-doorHalf, wallH, z - 0.25f}, {doorHalf * open, wallH, z - 0.25f},
                       {0, 0}, {doorHalf * (1 + open), 0}, {doorHalf * (1 + open), wallH}, {0, wallH});
            s.b.quadUv({doorHalf, 0, z - 0.12f}, {doorHalf * 0.55f, 0, z - 0.12f}, {doorHalf * 0.55f, wallH, z - 0.12f}, {doorHalf, wallH, z - 0.12f},
                       {0, 0}, {doorHalf * 0.45f, 0}, {doorHalf * 0.45f, wallH}, {0, wallH});
            // Dark interior behind the opening.
            s.col({0.02f, 0.022f, 0.022f}, MatPaint);
            s.b.quad({doorHalf, 0, z + 0.6f}, {-doorHalf, 0, z + 0.6f}, {-doorHalf, wallH, z + 0.6f}, {doorHalf, wallH, z + 0.6f});
        } else {
            s.b.quadUv({-hw, 0, z}, {hw, 0, z}, {hw, wallH, z}, {-hw, wallH, z}, {0, 0}, {w, 0}, {w, wallH}, {0, wallH});
        }
    }
    // Roof ventilators.
    s.col({0.25f, 0.27f, 0.26f}, MatMetal);
    for (int i = -1; i <= 1; ++i) s.b.cylinder({0, h - 0.2f, static_cast<float>(i) * d * 0.3f}, {0, h + 0.9f, static_cast<float>(i) * d * 0.3f}, 0.7f, 0.5f, 8, false, true);
}

void buildTower(Sb& s, const SceneryItem& it) {
    float h = it.size.y;
    float shaftH = h - 5.0f;
    // Annex building.
    s.col({0.62f, 0.60f, 0.55f}, MatWindows);
    s.b.setTransform(s.b.transform * mat4Translation({0.0f, 0.0f, 0.0f}));
    s.b.boxMapped({3.5f, 2.0f, 5.5f}, {5.5f, 2.0f, 4.0f});
    // Shaft.
    s.col({0.66f, 0.64f, 0.58f}, MatWindows);
    s.b.boxMapped({0, shaftH * 0.5f, 0}, {3.0f, shaftH * 0.5f, 3.0f});
    // Gallery floor and rail.
    s.col({0.30f, 0.30f, 0.29f}, MatConcrete);
    s.b.box({0, shaftH + 0.12f, 0}, {4.6f, 0.12f, 4.6f});
    s.col({0.8f, 0.8f, 0.78f}, MatMetal);
    for (int i = 0; i < 4; ++i) {
        float a = static_cast<float>(i) * kHalfPi;
        float c = std::cos(a), sn = std::sin(a);
        Vec3 p0{4.5f * c - 4.5f * sn, shaftH + 1.1f, 4.5f * sn + 4.5f * c}, p1{4.5f * c + 4.5f * sn, shaftH + 1.1f, 4.5f * sn - 4.5f * c};
        s.b.cylinder(p0, p1, 0.035f, 0.035f, 4, false, false);
        s.b.cylinder(p0 - Vec3{0, 1.0f, 0}, p0, 0.035f, 0.035f, 4, false, false);
    }
    // Glazed cab: eight inclined panes between corner posts.
    float cabY0 = shaftH + 0.24f, cabY1 = shaftH + 3.0f;
    for (int i = 0; i < 8; ++i) {
        float a0 = (static_cast<float>(i) + 0.5f) * kTwoPi / 8.0f, a1 = (static_cast<float>(i) + 1.5f) * kTwoPi / 8.0f;
        float r0 = 3.3f, r1 = 3.9f;
        Vec3 b0{std::cos(a0) * r0, cabY0, std::sin(a0) * r0}, b1{std::cos(a1) * r0, cabY0, std::sin(a1) * r0};
        Vec3 t0{std::cos(a0) * r1, cabY1, std::sin(a0) * r1}, t1{std::cos(a1) * r1, cabY1, std::sin(a1) * r1};
        s.col({0.62f, 0.60f, 0.55f}, MatConcrete);
        Vec3 m0 = lerp(b0, t0, 0.3f), m1 = lerp(b1, t1, 0.3f);
        s.b.quad(b1, b0, m0, m1);
        s.col({0.10f, 0.14f, 0.16f}, MatGlass);
        s.b.quad(m1, m0, t0, t1);
        s.col({0.20f, 0.20f, 0.20f}, MatMetal);
        s.b.cylinder(m0, t0, 0.07f, 0.07f, 4, false, false);
    }
    s.col({0.26f, 0.27f, 0.27f}, MatConcrete);
    s.b.cylinder({0, cabY1, 0}, {0, cabY1 + 0.5f, 0}, 4.3f, 3.6f, 8, true, true);
    s.col({0.75f, 0.75f, 0.72f}, MatMetal);
    s.b.cylinder({0.8f, cabY1 + 0.5f, 0.5f}, {0.8f, h + 1.5f, 0.5f}, 0.05f, 0.03f, 5, false, false);
    s.col({0.9f, 0.1f, 0.05f}, MatLamp);
    s.b.ellipsoid({-1.2f, cabY1 + 0.75f, -0.8f}, {0.22f, 0.22f, 0.22f}, 4, 6);
}

void buildMast(Sb& s, const SceneryItem& it) {
    float h = it.size.y;
    const int bands = 6;
    for (int i = 0; i < bands; ++i) {
        float y0 = h * static_cast<float>(i) / bands, y1 = h * static_cast<float>(i + 1) / bands;
        s.col(i % 2 ? Vec3{0.85f, 0.85f, 0.82f} : Vec3{0.75f, 0.10f, 0.06f}, MatMetal);
        float r0 = 0.45f - 0.3f * static_cast<float>(i) / bands, r1 = 0.45f - 0.3f * static_cast<float>(i + 1) / bands;
        s.b.cylinder({0, y0, 0}, {0, y1, 0}, r0, r1, 4, false, i == bands - 1);
    }
    s.col({0.15f, 0.15f, 0.15f}, MatMetal);
    for (int i = 0; i < 3; ++i) {
        float a = static_cast<float>(i) * kTwoPi / 3.0f + 0.4f;
        s.b.cylinder({0, h * 0.8f, 0}, {std::cos(a) * 12.0f, 0.0f, std::sin(a) * 12.0f}, 0.02f, 0.02f, 3, false, false);
    }
    s.col({1.0f, 0.12f, 0.05f}, MatLamp);
    s.b.ellipsoid({0, h + 0.15f, 0}, {0.18f, 0.18f, 0.18f}, 4, 6);
}

void buildDrum(Sb& s, const SceneryItem& it) {
    const Vec3 colors[4] = {{0.45f, 0.08f, 0.05f}, {0.16f, 0.20f, 0.12f}, {0.10f, 0.16f, 0.30f}, {0.42f, 0.36f, 0.10f}};
    s.col(colors[it.variant % 4u] * (0.8f + 0.4f * hashToUnit(hashU32(it.variant))), MatMetal);
    float r = it.size.x * 0.5f, h = it.size.y;
    const Vec2 prof[] = {{0, r}, {h * 0.30f, r}, {h * 0.33f, r * 1.04f}, {h * 0.36f, r}, {h * 0.64f, r}, {h * 0.67f, r * 1.04f}, {h * 0.70f, r}, {h, r}};
    s.b.lathe({0, 0, 0}, {0, 1, 0}, prof, 8, 10, false);
    s.b.cylinder({0, h - 0.03f, 0}, {0, h, 0}, r, r, 10, false, true);
}

void buildTruck(Sb& s, const SceneryItem& it) {
    float w = it.size.x, len = it.size.z;
    float hw = w * 0.5f;
    // Chassis.
    s.col({0.06f, 0.06f, 0.06f}, MatMetal);
    s.b.box({0, 0.75f, 0.3f}, {hw * 0.75f, 0.12f, len * 0.5f - 0.3f});
    // Cab at the front (-Z).
    s.col({0.20f, 0.24f, 0.16f}, MatPaint);
    s.b.box({0, 1.55f, -len * 0.5f + 1.0f}, {hw * 0.92f, 0.75f, 0.9f});
    s.b.box({0, 1.15f, -len * 0.5f + 0.25f}, {hw * 0.85f, 0.4f, 0.3f});
    s.col({0.08f, 0.11f, 0.13f}, MatGlass);
    s.b.quad({hw * 0.8f, 1.6f, -len * 0.5f + 0.09f}, {-hw * 0.8f, 1.6f, -len * 0.5f + 0.09f}, {-hw * 0.8f, 2.2f, -len * 0.5f + 0.09f}, {hw * 0.8f, 2.2f, -len * 0.5f + 0.09f});
    // Tank.
    s.col({0.55f, 0.53f, 0.20f}, MatMetal);
    const Vec2 tank[] = {{0.0f, 0.0f}, {0.05f, 0.75f}, {0.35f, 1.0f}, {len * 0.62f - 0.35f, 1.0f}, {len * 0.62f - 0.05f, 0.75f}, {len * 0.62f, 0.0f}};
    s.b.lathe({0, 1.85f, -len * 0.5f + 2.1f}, {0, 0, 1}, tank, 6, 14);
    s.col({0.2f, 0.2f, 0.2f}, MatMetal);
    s.b.cylinder({0, 2.8f, 0.6f}, {0, 3.0f, 0.6f}, 0.3f, 0.3f, 8, false, true);
    for (float z : {-len * 0.5f + 1.0f, len * 0.5f - 2.2f, len * 0.5f - 1.0f}) {
        s.wheel({-hw + 0.15f, 0.48f, z}, 0.48f, 0.16f);
        s.wheel({hw - 0.15f, 0.48f, z}, 0.48f, 0.16f);
    }
}

void buildJeep(Sb& s, const SceneryItem& it) {
    float hw = it.size.x * 0.5f, hl = it.size.z * 0.5f;
    Vec3 body = it.variant ? Vec3{0.22f, 0.25f, 0.17f} : Vec3{0.25f, 0.27f, 0.20f};
    s.col(body, MatPaint);
    s.b.box({0, 0.75f, 0.2f}, {hw, 0.28f, hl - 0.25f});
    s.b.box({0, 0.92f, -hl + 0.65f}, {hw * 0.9f, 0.22f, 0.6f});
    s.b.box({0, 0.95f, hl - 0.35f}, {hw, 0.2f, 0.3f});
    s.col({0.05f, 0.05f, 0.05f}, MatMetal);
    s.b.box({0, 1.35f, -hl + 1.28f}, {hw * 0.95f, 0.28f, 0.025f});
    s.col({0.09f, 0.08f, 0.07f}, MatFabric);
    s.b.box({-0.4f, 1.0f, 0.1f}, {0.25f, 0.3f, 0.25f});
    s.b.box({0.4f, 1.0f, 0.1f}, {0.25f, 0.3f, 0.25f});
    for (float z : {-hl + 0.65f, hl - 0.7f}) {
        s.wheel({-hw + 0.05f, 0.38f, z}, 0.38f, 0.13f);
        s.wheel({hw - 0.05f, 0.38f, z}, 0.38f, 0.13f);
    }
}

void buildTractor(Sb& s, const SceneryItem& it) {
    float hw = it.size.x * 0.5f, hl = it.size.z * 0.5f;
    s.col({0.55f, 0.10f, 0.06f}, MatPaint);
    s.b.box({0, 1.0f, -0.4f}, {0.38f, 0.4f, hl - 0.45f});
    s.col({0.07f, 0.07f, 0.07f}, MatMetal);
    s.b.box({0, 1.25f, 0.9f}, {0.45f, 0.5f, 0.45f});
    s.b.cylinder({0.2f, 1.4f, -1.0f}, {0.2f, 2.0f, -1.0f}, 0.05f, 0.05f, 5, false, true);
    s.wheel({-hw + 0.2f, 0.75f, 0.9f}, 0.75f, 0.2f);
    s.wheel({hw - 0.2f, 0.75f, 0.9f}, 0.75f, 0.2f);
    s.wheel({-hw + 0.3f, 0.4f, -1.1f}, 0.4f, 0.12f);
    s.wheel({hw - 0.3f, 0.4f, -1.1f}, 0.4f, 0.12f);
}

void buildFence(Sb& s, const SceneryItem& it) {
    float len = it.size.z, h = it.size.y;
    int posts = std::max(2, static_cast<int>(len / 4.0f) + 1);
    s.col({0.42f, 0.40f, 0.36f}, MatConcrete);
    for (int i = 0; i < posts; ++i) {
        float z = len * static_cast<float>(i) / static_cast<float>(posts - 1);
        s.b.box({0, h * 0.5f, z}, {0.05f, h * 0.5f, 0.05f});
    }
    // Wire mesh as two thin translucent-looking bands and three strands.
    s.col({0.33f, 0.34f, 0.33f}, MatMetal);
    for (float y : {h * 0.98f, h * 0.66f, h * 0.33f, 0.08f}) {
        s.b.quad({-0.012f, y - 0.012f, 0}, {-0.012f, y - 0.012f, len}, {-0.012f, y + 0.012f, len}, {-0.012f, y + 0.012f, 0});
        s.b.quad({0.012f, y - 0.012f, len}, {0.012f, y - 0.012f, 0}, {0.012f, y + 0.012f, 0}, {0.012f, y + 0.012f, len});
    }
}

void buildWindsockPole(Sb& s, const SceneryItem& it) {
    float h = it.size.y;
    for (int i = 0; i < 4; ++i) {
        s.col(i % 2 ? Vec3{0.85f, 0.85f, 0.82f} : Vec3{0.80f, 0.25f, 0.05f}, MatMetal);
        s.b.cylinder({0, h * static_cast<float>(i) / 4.0f, 0}, {0, h * static_cast<float>(i + 1) / 4.0f, 0}, 0.07f, 0.06f, 6, false, i == 3);
    }
    s.col({0.3f, 0.3f, 0.3f}, MatConcrete);
    s.b.box({0, 0.1f, 0}, {0.35f, 0.1f, 0.35f});
}

void buildLighthouse(Sb& s, const SceneryItem& it) {
    float h = it.size.y;
    float towerH = h - 5.5f;
    float r0 = it.size.x * 0.5f, r1 = r0 * 0.66f;
    // Tower: white with two red bands.
    const float bandEdges[] = {0.0f, 0.22f, 0.38f, 0.60f, 0.76f, 1.0f};
    for (int i = 0; i < 5; ++i) {
        bool red = (i == 1 || i == 3);
        s.col(red ? Vec3{0.62f, 0.07f, 0.05f} : Vec3{0.86f, 0.85f, 0.81f}, MatConcrete);
        float y0 = bandEdges[i] * towerH, y1 = bandEdges[i + 1] * towerH;
        s.b.cylinder({0, y0, 0}, {0, y1, 0}, lerpf(r0, r1, bandEdges[i]), lerpf(r0, r1, bandEdges[i + 1]), 20, false, false);
    }
    // Door and small windows (dark insets).
    s.col({0.10f, 0.07f, 0.05f}, MatWood);
    s.b.box({0, 1.1f, -r0 + 0.05f}, {0.55f, 1.1f, 0.08f});
    s.col({0.05f, 0.07f, 0.08f}, MatGlass);
    for (int i = 0; i < 3; ++i) {
        float y = towerH * (0.3f + 0.2f * static_cast<float>(i));
        float r = lerpf(r0, r1, y / towerH);
        s.b.box({0, y, -r + 0.03f}, {0.3f, 0.5f, 0.06f});
    }
    // Gallery.
    s.col({0.20f, 0.20f, 0.20f}, MatMetal);
    s.b.cylinder({0, towerH, 0}, {0, towerH + 0.25f, 0}, r1 + 0.9f, r1 + 0.9f, 20, true, true);
    for (int i = 0; i < 16; ++i) {
        float a = static_cast<float>(i) * kTwoPi / 16.0f, a2 = static_cast<float>(i + 1) * kTwoPi / 16.0f;
        Vec3 p{std::cos(a) * (r1 + 0.85f), towerH + 0.25f, std::sin(a) * (r1 + 0.85f)}, q{std::cos(a2) * (r1 + 0.85f), towerH + 0.25f, std::sin(a2) * (r1 + 0.85f)};
        s.b.cylinder(p, p + Vec3{0, 1.0f, 0}, 0.03f, 0.03f, 3, false, false);
        s.b.cylinder(p + Vec3{0, 1.0f, 0}, q + Vec3{0, 1.0f, 0}, 0.03f, 0.03f, 3, false, false);
    }
    // Lantern room: base ring, glass, lamp and roof.
    s.col({0.84f, 0.83f, 0.80f}, MatConcrete);
    s.b.cylinder({0, towerH + 0.25f, 0}, {0, towerH + 1.2f, 0}, r1 * 0.9f, r1 * 0.9f, 16, false, true);
    s.col({0.12f, 0.16f, 0.17f}, MatGlass);
    s.b.cylinder({0, towerH + 1.2f, 0}, {0, towerH + 3.6f, 0}, r1 * 0.82f, r1 * 0.82f, 12, false, false);
    s.col({0.15f, 0.15f, 0.15f}, MatMetal);
    for (int i = 0; i < 12; ++i) {
        float a = static_cast<float>(i) * kTwoPi / 12.0f;
        s.b.cylinder({std::cos(a) * r1 * 0.83f, towerH + 1.2f, std::sin(a) * r1 * 0.83f}, {std::cos(a) * r1 * 0.83f, towerH + 3.6f, std::sin(a) * r1 * 0.83f}, 0.04f, 0.04f, 3, false, false);
    }
    s.col({1.0f, 0.93f, 0.70f}, MatLamp);
    s.b.ellipsoid({0, towerH + 2.4f, 0}, {0.5f, 0.7f, 0.5f}, 6, 8);
    s.col({0.45f, 0.08f, 0.06f}, MatMetal);
    s.b.cylinder({0, towerH + 3.6f, 0}, {0, towerH + 5.1f, 0}, r1 * 0.95f, 0.15f, 16, false, true);
    s.b.cylinder({0, towerH + 5.1f, 0}, {0, towerH + 5.9f, 0}, 0.06f, 0.03f, 4, false, true);
}

void buildHouse(Sb& s, Vec3 size, uint32_t variant, bool keeper) {
    float w = size.x, h = size.y, d = size.z;
    Rng r(variant ^ 0x51u);
    const Vec3 walls[5] = {{0.78f, 0.74f, 0.66f}, {0.70f, 0.62f, 0.50f}, {0.82f, 0.80f, 0.76f}, {0.62f, 0.58f, 0.52f}, {0.74f, 0.66f, 0.58f}};
    const Vec3 roofs[4] = {{0.40f, 0.16f, 0.10f}, {0.30f, 0.13f, 0.09f}, {0.20f, 0.20f, 0.21f}, {0.36f, 0.20f, 0.12f}};
    Vec3 wall = keeper ? Vec3{0.86f, 0.85f, 0.80f} : walls[r.nextU32() % 5u] * r.range(0.9f, 1.05f);
    Vec3 roof = keeper ? Vec3{0.42f, 0.12f, 0.08f} : roofs[r.nextU32() % 4u] * r.range(0.85f, 1.1f);
    float roofH = minf(h * 0.42f, w * 0.42f), wallH = h - roofH;
    s.col(wall, MatWindows);
    s.b.boxMapped({0, wallH * 0.5f, 0}, {w * 0.5f, wallH * 0.5f, d * 0.5f}, false);
    s.gableRoof(w, d, wallH, roofH, 0.35f, roof, wall, MatMasonry);
    s.col({0.36f, 0.24f, 0.19f}, MatMasonry);
    s.b.box({w * 0.2f, wallH + roofH * 0.9f, d * 0.25f}, {0.35f, roofH * 0.55f, 0.35f});
    s.col({0.16f, 0.10f, 0.07f}, MatWood);
    s.b.box({0.6f, 1.0f, -d * 0.5f - 0.03f}, {0.5f, 1.0f, 0.05f});
}

void buildWarehouse(Sb& s, const SceneryItem& it) {
    float w = it.size.x, h = it.size.y, d = it.size.z;
    const Vec3 tones[3] = {{0.42f, 0.30f, 0.24f}, {0.36f, 0.38f, 0.38f}, {0.44f, 0.40f, 0.30f}};
    Vec3 wall = tones[it.variant % 3u];
    float roofH = 2.6f, wallH = h - roofH;
    s.col(wall, MatIndustrial);
    s.b.boxMapped({0, wallH * 0.5f, 0}, {w * 0.5f, wallH * 0.5f, d * 0.5f}, false);
    // The ridge runs along the long side: build the gable roof rotated by 90 degrees.
    Mat4 saved = s.b.transform;
    s.b.setTransform(saved * mat4RotationAxis({0, 1, 0}, kHalfPi));
    s.gableRoof(d, w, wallH, roofH, 0.5f, Vec3{0.30f, 0.31f, 0.32f}, wall * 0.9f, MatCorrugated);
    s.b.setTransform(saved);
    // Loading doors on the front (-Z, facing the quay).
    s.col({0.12f, 0.16f, 0.14f}, MatWood);
    for (int i = -2; i <= 2; ++i) s.b.box({static_cast<float>(i) * w * 0.19f, 2.2f, -d * 0.5f - 0.04f}, {2.4f, 2.2f, 0.06f});
}

void buildCrane(Sb& s, const SceneryItem& it) {
    float w = it.size.x, d = it.size.z;
    Vec3 steel{0.46f, 0.42f, 0.14f};
    s.col(steel, MatMetal);
    float lx = w * 0.5f - 0.4f, lz = d * 0.5f - 0.4f, legH = 8.0f;
    for (int i = 0; i < 4; ++i) {
        float x = (i & 1) ? lx : -lx, z = (i & 2) ? lz : -lz;
        s.b.box({x, legH * 0.5f, z}, {0.35f, legH * 0.5f, 0.35f});
        s.col({0.08f, 0.08f, 0.08f}, MatMetal);
        s.b.box({x, 0.3f, z}, {0.6f, 0.3f, 0.9f});
        s.col(steel, MatMetal);
    }
    s.b.box({0, legH + 0.4f, 0}, {w * 0.5f, 0.4f, d * 0.5f});
    // Slewing house.
    s.col({0.36f, 0.38f, 0.36f}, MatIndustrial);
    s.b.boxMapped({0.5f, legH + 2.3f, 0}, {2.2f, 1.5f, 2.6f});
    s.col({0.09f, 0.12f, 0.13f}, MatGlass);
    s.b.box({-1.2f, legH + 2.7f, -2.0f}, {0.7f, 0.6f, 0.7f});
    // Tower, jib and counterweight.
    s.col(steel, MatMetal);
    Vec3 pivot{0, legH + 3.8f, 0};
    Vec3 apex{0.5f, legH + 12.0f, 0.0f};
    for (float z : {-0.8f, 0.8f}) s.b.cylinder(pivot + Vec3{-1.2f, 0, z}, apex, 0.16f, 0.12f, 5, false, false);
    Vec3 jibTip{-13.0f, legH + 13.5f, 0.0f};
    for (float z : {-0.6f, 0.6f}) {
        s.b.cylinder(pivot + Vec3{-1.5f, 0.0f, z}, jibTip, 0.2f, 0.1f, 5, false, false);
        s.b.cylinder(pivot + Vec3{-1.5f, 1.4f, z}, jibTip, 0.12f, 0.08f, 5, false, false);
    }
    for (int k = 1; k < 8; ++k) {
        float t = static_cast<float>(k) / 8.0f;
        Vec3 a = lerp(pivot + Vec3{-1.5f, 0.0f, -0.6f}, jibTip, t), b = lerp(pivot + Vec3{-1.5f, 1.4f, 0.6f}, jibTip, t + 0.06f);
        s.b.cylinder(a, b, 0.05f, 0.05f, 3, false, false);
    }
    s.b.cylinder(apex, jibTip, 0.04f, 0.04f, 3, false, false);
    s.b.cylinder(apex, pivot + Vec3{4.5f, 0.6f, 0.0f}, 0.1f, 0.1f, 4, false, false);
    s.col({0.14f, 0.14f, 0.14f}, MatConcrete);
    s.b.box(pivot + Vec3{4.6f, 0.2f, 0.0f}, {1.2f, 1.0f, 1.8f});
    s.col({0.05f, 0.05f, 0.05f}, MatMetal);
    s.b.cylinder(jibTip, jibTip - Vec3{0, 9.0f, 0}, 0.03f, 0.03f, 3, false, false);
    s.b.box(jibTip - Vec3{0, 9.3f, 0}, {0.25f, 0.3f, 0.25f});
}

void buildPier(Sb& s, const SceneryItem& it) {
    float w = it.size.x, h = it.size.y, d = it.size.z;
    bool quay = it.variant == 1;
    s.col(quay ? Vec3{0.36f, 0.36f, 0.34f} : Vec3{0.40f, 0.39f, 0.36f}, MatConcrete);
    // Deck with the top at y = h; the slab reaches below the water line.
    s.b.boxMapped({0, h * 0.5f - 1.5f, 0}, {w * 0.5f, h * 0.5f + 1.5f, d * 0.5f});
    // Bollards along the edges.
    s.col({0.06f, 0.06f, 0.06f}, MatMetal);
    if (quay) {
        for (float z = -d * 0.5f + 12.0f; z < d * 0.5f; z += 24.0f) s.b.cylinder({w * 0.5f - 1.0f, h, z}, {w * 0.5f - 1.0f, h + 0.55f, z}, 0.22f, 0.3f, 8, false, true);
    } else {
        bool alongX = w > d;
        float len = alongX ? w : d;
        for (float t = -len * 0.5f + 6.0f; t < len * 0.5f; t += 14.0f) {
            for (float side : {-1.0f, 1.0f}) {
                Vec3 p = alongX ? Vec3{t, h, side * (d * 0.5f - 0.6f)} : Vec3{side * (w * 0.5f - 0.6f), h, t};
                s.b.cylinder(p, p + Vec3{0, 0.5f, 0}, 0.18f, 0.25f, 8, false, true);
            }
        }
    }
}

void buildJetty(Sb& s, const SceneryItem& it) {
    float w = it.size.x, h = it.size.y, d = it.size.z;
    s.col({0.30f, 0.23f, 0.16f}, MatWood);
    s.b.boxMapped({0, h - 0.12f, 0}, {w * 0.5f, 0.12f, d * 0.5f}, true, true);
    s.col({0.17f, 0.13f, 0.10f}, MatWood);
    for (float z = -d * 0.5f + 2.0f; z < d * 0.5f; z += 6.0f) {
        for (float x : {-w * 0.5f + 0.35f, w * 0.5f - 0.35f}) s.b.cylinder({x, -3.0f, z}, {x, h + 0.5f, z}, 0.17f, 0.17f, 6, false, true);
        s.b.box({0, h - 0.4f, z}, {w * 0.5f, 0.1f, 0.1f});
    }
}

void buildBreakwater(Sb& s, const SceneryItem& it, uint32_t seed) {
    // Rock mound: trapezoid cross-section with a noisy surface, from z = 0 to the segment length.
    float len = it.size.z, top = it.size.y, halfBase = it.size.x * 0.5f + 3.5f, halfTop = 2.2f;
    int nz = std::max(2, static_cast<int>(len / 3.0f));
    const int nx = 8;
    s.col({0.33f, 0.32f, 0.30f}, MatRock);
    Vec3 origin = s.b.transform.translation();
    s.b.patch([&](float u, float v) {
        float z = v * len;
        float a = (u * 2.0f - 1.0f);
        float x = a * halfBase;
        float t = saturate((halfBase - absf(x)) / (halfBase - halfTop));
        float y = -2.5f + (top + 2.5f) * smoothstep(0.0f, 1.0f, t);
        Vec3 w = transformPoint(s.b.transform, {x, 0.0f, z}) ;
        float n = gradientNoise3(w.x * 0.45f, y * 0.4f, w.z * 0.45f, seed) * 0.55f + gradientNoise2(w.x * 1.3f, w.z * 1.3f, seed + 3u) * 0.22f;
        (void)origin;
        return Vec3{x + n * 0.5f, y + n * (0.35f + 0.5f * t), z};
    }, nx, nz, {0, 0, 1, 1}, true);
}

void buildBoat(Sb& s, const SceneryItem& it) {
    float hw = it.size.x * 0.5f, len = it.size.z;
    const Vec3 hulls[4] = {{0.10f, 0.20f, 0.36f}, {0.42f, 0.10f, 0.08f}, {0.70f, 0.69f, 0.64f}, {0.10f, 0.28f, 0.20f}};
    Vec3 hull = hulls[it.variant % 4u];
    // Hull: pointed bow at -Z, transom at +Z. u goes around the section from port rail to starboard rail.
    auto hullFn = [&](float u, float v) {
        float z = lerpf(-len * 0.5f, len * 0.5f, v);
        float bow = saturate((z + len * 0.5f) / (len * 0.42f));
        float half = hw * std::pow(bow, 0.62f) * (1.0f - 0.12f * smoothstep(0.75f, 1.0f, v));
        float a = (u * 2.0f - 1.0f);
        float sheer = 1.15f + 0.55f * sqr(1.0f - bow);
        float x = half * std::sin(a * kHalfPi);
        float y = -0.65f + (sheer + 0.65f) * (1.0f - std::pow(std::cos(a * kHalfPi), 0.75f));
        return Vec3{x, y, z};
    };
    s.col(hull, MatHull);
    s.b.patch(hullFn, 10, 12, {0, 0, 1, 1}, true);
    // Transom and deck.
    s.b.quad({-hw * 0.88f, 1.15f, len * 0.5f}, {hw * 0.88f, 1.15f, len * 0.5f}, {hw * 0.3f, -0.5f, len * 0.5f}, {-hw * 0.3f, -0.5f, len * 0.5f});
    s.col({0.42f, 0.35f, 0.25f}, MatWood);
    for (int i = 0; i < 6; ++i) {
        float v0 = 0.04f + 0.96f * static_cast<float>(i) / 6.0f, v1 = 0.04f + 0.96f * static_cast<float>(i + 1) / 6.0f;
        Vec3 a = hullFn(0.0f, v0), b = hullFn(1.0f, v0), c = hullFn(1.0f, v1), e = hullFn(0.0f, v1);
        a.y = b.y = c.y = e.y = 0.95f;
        a.x *= 0.96f; b.x *= 0.96f; c.x *= 0.96f; e.x *= 0.96f;
        s.b.quad(a, e, c, b);
    }
    // Wheelhouse, mast and boom.
    s.col({0.80f, 0.79f, 0.74f}, MatWindows);
    s.b.boxMapped({0, 1.95f, len * 0.16f}, {hw * 0.55f, 1.0f, 1.3f});
    s.col({0.25f, 0.10f, 0.08f}, MatPaint);
    s.b.box({0, 3.0f, len * 0.16f}, {hw * 0.62f, 0.06f, 1.45f});
    s.col({0.30f, 0.24f, 0.18f}, MatWood);
    s.b.cylinder({0, 0.95f, -len * 0.12f}, {0, it.size.y, -len * 0.12f}, 0.08f, 0.05f, 6, false, true);
    s.b.cylinder({0, 2.2f, -len * 0.12f}, {0, 3.4f, -len * 0.4f}, 0.05f, 0.04f, 5, false, false);
    s.col({0.05f, 0.05f, 0.05f}, MatMetal);
    s.b.cylinder({0, it.size.y - 0.2f, -len * 0.12f}, {0, 1.3f, -len * 0.48f}, 0.012f, 0.012f, 3, false, false);
    s.b.cylinder({0, it.size.y - 0.2f, -len * 0.12f}, {0, 3.0f, len * 0.2f}, 0.012f, 0.012f, 3, false, false);
}

void buildShip(Sb& s, const SceneryItem& it) {
    float hw = it.size.x * 0.5f, len = it.size.z;
    float deck = 5.2f;
    // Hull: bow at -Z. Rows of the patch: v along the length; u from port rail down around the keel to starboard rail.
    auto hullFn = [&](float u, float v) {
        float z = lerpf(-len * 0.5f, len * 0.5f, v);
        float fromBow = (z + len * 0.5f) / len;
        float fullness = std::pow(saturate(fromBow / 0.2f), 0.65f) * (1.0f - 0.22f * sqr(saturate((fromBow - 0.82f) / 0.18f)));
        float half = hw * fullness;
        float a = u * 2.0f - 1.0f;
        float sheer = deck + 2.3f * sqr(saturate(1.0f - fromBow / 0.3f)) + 0.6f * sqr(saturate((fromBow - 0.8f) / 0.2f));
        float side = std::pow(absf(a), 0.32f);
        float x = signf(a) * half * side * (1.0f + 0.10f * (1.0f - fullness) * (1.0f - absf(a))) * (0.82f + 0.18f * absf(a));
        float y = -5.5f + (sheer + 5.5f) * std::pow(absf(a), 2.6f);
        return Vec3{x, y, z};
    };
    // Black topsides, red bottom: color by rows is not possible within one patch, so the shader paints the
    // boot topping from the height (hull material).
    s.col({0.035f, 0.04f, 0.045f}, MatHull);
    s.b.patch(hullFn, 22, 40, {0, 0, 1, 1}, true);
    // Transom.
    s.b.quad({-hw * 0.74f, deck + 0.6f, len * 0.5f}, {hw * 0.74f, deck + 0.6f, len * 0.5f}, {hw * 0.3f, -3.0f, len * 0.5f}, {-hw * 0.3f, -3.0f, len * 0.5f});
    // Main deck.
    s.col({0.34f, 0.20f, 0.14f}, MatMetal);
    const int deckSegs = 20;
    for (int i = 0; i < deckSegs; ++i) {
        float v0 = 0.015f + 0.985f * static_cast<float>(i) / deckSegs, v1 = 0.015f + 0.985f * static_cast<float>(i + 1) / deckSegs;
        Vec3 a = hullFn(0.0f, v0), b = hullFn(1.0f, v0), c = hullFn(1.0f, v1), e = hullFn(0.0f, v1);
        a.y -= 1.1f; b.y -= 1.1f; c.y -= 1.1f; e.y -= 1.1f;
        s.b.quad(a, e, c, b);
    }
    // Forecastle and poop decks.
    s.col({0.30f, 0.18f, 0.13f}, MatMetal);
    // Cargo hatches and coamings.
    for (float z : {-len * 0.30f, -len * 0.13f, len * 0.04f}) {
        s.col({0.20f, 0.21f, 0.22f}, MatMetal);
        s.b.box({0, deck - 0.4f, z}, {hw * 0.52f, 0.75f, len * 0.062f});
        s.col({0.33f, 0.27f, 0.18f}, MatFabric);
        s.b.box({0, deck + 0.4f, z}, {hw * 0.5f, 0.08f, len * 0.06f});
    }
    // Superstructure aft.
    float sz = len * 0.27f;
    s.col({0.84f, 0.83f, 0.78f}, MatWindows);
    s.b.boxMapped({0, deck + 1.0f, sz}, {hw * 0.82f, 2.1f, len * 0.105f});
    s.b.boxMapped({0, deck + 4.2f, sz - 1.0f}, {hw * 0.68f, 1.25f, len * 0.08f});
    s.b.boxMapped({0, deck + 6.6f, sz - 3.0f}, {hw * 0.56f, 1.2f, len * 0.045f});
    s.col({0.10f, 0.14f, 0.15f}, MatGlass);
    s.b.box({0, deck + 6.9f, sz - 3.0f - len * 0.045f}, {hw * 0.5f, 0.42f, 0.06f});
    // Bridge wings.
    s.col({0.80f, 0.79f, 0.74f}, MatPaint);
    s.b.box({0, deck + 5.5f, sz - 3.0f}, {hw * 0.98f, 0.07f, 1.6f});
    // Funnel with an orange band.
    s.col({0.05f, 0.05f, 0.055f}, MatMetal);
    s.b.cylinder({0, deck + 5.4f, sz + 5.0f}, {0, deck + 8.4f, sz + 5.6f}, 1.75f, 1.6f, 16, false, false);
    s.col({0.78f, 0.36f, 0.06f}, MatMetal);
    s.b.cylinder({0, deck + 8.4f, sz + 5.6f}, {0, deck + 10.0f, sz + 5.9f}, 1.6f, 1.55f, 16, false, false);
    s.col({0.04f, 0.04f, 0.045f}, MatMetal);
    s.b.cylinder({0, deck + 10.0f, sz + 5.9f}, {0, deck + 11.2f, sz + 6.1f}, 1.55f, 1.5f, 16, false, true);
    // Masts with derricks.
    for (float z : {-len * 0.385f, -len * 0.215f, -len * 0.045f}) {
        s.col({0.62f, 0.50f, 0.22f}, MatMetal);
        s.b.cylinder({0, deck - 0.4f, z}, {0, it.size.y - 2.0f, z}, 0.34f, 0.2f, 8, false, true);
        s.b.box({0, deck + 9.0f, z}, {2.6f, 0.12f, 0.12f});
        for (float sgn : {-1.0f, 1.0f}) {
            s.b.cylinder({sgn * 0.5f, deck + 1.2f, z + 0.6f}, {sgn * 2.2f, deck + 7.5f, z + len * 0.065f}, 0.13f, 0.09f, 5, false, false);
            s.col({0.05f, 0.05f, 0.05f}, MatMetal);
            s.b.cylinder({0, it.size.y - 2.6f, z}, {sgn * 2.2f, deck + 7.5f, z + len * 0.065f}, 0.02f, 0.02f, 3, false, false);
            s.col({0.62f, 0.50f, 0.22f}, MatMetal);
        }
    }
    // Bow details: anchor winch and jack staff.
    s.col({0.12f, 0.12f, 0.12f}, MatMetal);
    s.b.box({0, deck + 1.9f, -len * 0.455f}, {1.6f, 0.5f, 1.2f});
    s.b.cylinder({0, deck + 2.0f, -len * 0.49f}, {0, deck + 5.0f, -len * 0.49f}, 0.06f, 0.04f, 4, false, false);
    // Lifeboats.
    s.col({0.85f, 0.84f, 0.80f}, MatPaint);
    for (float sgn : {-1.0f, 1.0f}) s.b.ellipsoid({sgn * hw * 0.72f, deck + 4.0f, sz + 3.0f}, {0.9f, 0.7f, 3.2f}, 5, 8);
}

void buildChurch(Sb& s, const SceneryItem& it) {
    float w = it.size.x, d = it.size.z, h = it.size.y;
    Vec3 stone{0.60f, 0.57f, 0.52f};
    float naveH = 7.0f;
    s.col(stone, MatMasonry);
    s.b.boxMapped({0, naveH * 0.5f, 2.0f}, {w * 0.5f, naveH * 0.5f, d * 0.5f - 2.0f}, false);
    Mat4 saved = s.b.transform;
    s.b.setTransform(saved * mat4Translation({0, 0, 2.0f}));
    s.gableRoof(w, d - 4.0f, naveH, 4.2f, 0.3f, {0.22f, 0.22f, 0.24f}, stone, MatMasonry);
    s.b.setTransform(saved);
    // Tower at the front with a spire.
    float tw = 2.6f, towerH = h - 8.0f;
    s.col(stone * 0.96f, MatMasonry);
    s.b.boxMapped({0, towerH * 0.5f, -d * 0.5f + tw}, {tw, towerH * 0.5f, tw}, false);
    s.col({0.05f, 0.05f, 0.06f}, MatGlass);
    s.b.box({0, towerH - 1.6f, -d * 0.5f - 0.02f}, {0.5f, 0.9f, 0.05f});
    s.col({0.14f, 0.10f, 0.07f}, MatWood);
    s.b.box({0, 1.3f, -d * 0.5f - 0.02f}, {0.8f, 1.3f, 0.05f});
    s.col({0.20f, 0.21f, 0.23f}, MatRoofTile);
    Vec3 apex{0, h, -d * 0.5f + tw};
    Vec3 c[4] = {{-tw - 0.2f, towerH, -d * 0.5f - 0.2f}, {tw + 0.2f, towerH, -d * 0.5f - 0.2f}, {tw + 0.2f, towerH, -d * 0.5f + 2 * tw + 0.2f}, {-tw - 0.2f, towerH, -d * 0.5f + 2 * tw + 0.2f}};
    for (int i = 0; i < 4; ++i) s.b.tri(c[(i + 1) % 4], c[i], apex);
}

void buildBarn(Sb& s, const SceneryItem& it) {
    float w = it.size.x, d = it.size.z, h = it.size.y;
    float wallH = h * 0.55f;
    s.col({0.34f, 0.12f, 0.08f}, MatWood);
    s.b.boxMapped({0, wallH * 0.5f, 0}, {w * 0.5f, wallH * 0.5f, d * 0.5f}, false);
    s.gableRoof(w, d, wallH, h - wallH, 0.4f, {0.24f, 0.24f, 0.25f}, {0.34f, 0.12f, 0.08f}, MatWood);
    s.col({0.70f, 0.68f, 0.62f}, MatWood);
    s.b.box({0, 1.6f, -d * 0.5f - 0.04f}, {1.8f, 1.6f, 0.05f});
}

} // namespace

// Stone walls follow the terrain; they are built directly in world space.
static void buildStoneWall(MeshBuilder& b, const World& world, const SceneryItem& it) {
    float len = it.size.z;
    int n = std::max(1, static_cast<int>(len / 6.0f));
    Vec3 dir{std::sin(it.yaw), 0.0f, std::cos(it.yaw)};
    Vec3 side{dir.z, 0.0f, -dir.x};
    Rng rng(it.variant);
    b.setTransform(Mat4{});
    float hw = it.size.x * 0.5f;
    Vec3 prevL, prevR, prevTL, prevTR;
    for (int i = 0; i <= n; ++i) {
        float t = len * static_cast<float>(i) / static_cast<float>(n);
        Vec3 p = it.pos + dir * t;
        p.y = world.height(p.x, p.z) - 0.15f;
        float h = it.size.y * rng.range(0.85f, 1.12f) + 0.15f;
        Vec3 l = p - side * hw, r = p + side * hw;
        Vec3 tl = p - side * (hw * 0.7f) + Vec3{0, h, 0}, tr = p + side * (hw * 0.7f) + Vec3{0, h, 0};
        if (i > 0) {
            float c = rng.range(0.85f, 1.1f);
            b.color = packColor(Vec3{0.40f, 0.39f, 0.36f} * c, MatRock);
            float t0 = t - len / static_cast<float>(n);
            b.quadUv(prevL, l, tl, prevTL, {t0, 0}, {t, 0}, {t, h}, {t0, h});
            b.quadUv(r, prevR, prevTR, tr, {t, 0}, {t0, 0}, {t0, h}, {t, h});
            b.quad(prevTL, tl, tr, prevTR);
        }
        prevL = l; prevR = r; prevTL = tl; prevTR = tr;
    }
}

void buildScenery(const World& world, SceneryBuild& out) {
    out.mesh.clear();
    out.groups.clear();
    const std::vector<SceneryItem>& items = world.scenery();
    // Group items into 512 m cells for culling.
    std::map<std::pair<int, int>, std::vector<size_t>> cells;
    for (size_t i = 0; i < items.size(); ++i) {
        const SceneryItem& it = items[i];
        cells[{static_cast<int>(std::floor(it.pos.x / 512.0f)), static_cast<int>(std::floor(it.pos.z / 512.0f))}].push_back(i);
    }
    for (auto& kv : cells) {
        size_t firstVertex = out.mesh.vertices.size();
        uint32_t firstIndex = static_cast<uint32_t>(out.mesh.indices.size());
        for (size_t idx : kv.second) {
            const SceneryItem& it = items[idx];
            Sb s(out.mesh, kWorldSeed ^ (static_cast<uint32_t>(idx) * 7919u));
            Mat4 xf = mat4Translation(it.pos) * mat4RotationAxis({0.0f, 1.0f, 0.0f}, it.yaw);
            s.b.setTransform(xf);
            switch (it.kind) {
                case SceneryKind::Hangar: buildHangar(s, it); break;
                case SceneryKind::ControlTower: buildTower(s, it); break;
                case SceneryKind::RadioMast: buildMast(s, it); break;
                case SceneryKind::FuelDrum: buildDrum(s, it); break;
                case SceneryKind::FuelTruck: buildTruck(s, it); break;
                case SceneryKind::Jeep: buildJeep(s, it); break;
                case SceneryKind::Tractor: buildTractor(s, it); break;
                case SceneryKind::FencePost: buildFence(s, it); break;
                case SceneryKind::Windsock:
                    buildWindsockPole(s, it);
                    out.windsockTop = it.pos + Vec3{0.0f, it.size.y - 0.35f, 0.0f};
                    break;
                case SceneryKind::Lighthouse: buildLighthouse(s, it); break;
                case SceneryKind::KeeperHouse: buildHouse(s, it.size, 7u, true); break;
                case SceneryKind::Warehouse: buildWarehouse(s, it); break;
                case SceneryKind::HarborCrane: buildCrane(s, it); break;
                case SceneryKind::Pier: buildPier(s, it); break;
                case SceneryKind::BreakwaterSegment: buildBreakwater(s, it, kWorldSeed + 500u); break;
                case SceneryKind::FishingBoat: buildBoat(s, it); break;
                case SceneryKind::CargoShip: buildShip(s, it); break;
                case SceneryKind::House: buildHouse(s, it.size, it.variant, false); break;
                case SceneryKind::Church: buildChurch(s, it); break;
                case SceneryKind::Barn: buildBarn(s, it); break;
                case SceneryKind::StoneWall: buildStoneWall(s.b, world, it); break;
                case SceneryKind::Jetty: buildJetty(s, it); break;
                default: break;
            }
        }
        if (out.mesh.vertices.size() == firstVertex) continue;
        Aabb box = meshBounds(out.mesh, firstVertex);
        MeshRange r;
        r.firstIndex = firstIndex;
        r.indexCount = static_cast<uint32_t>(out.mesh.indices.size()) - firstIndex;
        r.center = box.center();
        r.radius = length(box.halfSize());
        out.groups.push_back(r);
    }

    auto beginRange = [&](MeshRange& r) { r.firstIndex = static_cast<uint32_t>(out.mesh.indices.size()); };
    auto endRange = [&](MeshRange& r, float radius) {
        r.indexCount = static_cast<uint32_t>(out.mesh.indices.size()) - r.firstIndex;
        r.radius = radius;
    };
    // Windsock fabric: a tapered sleeve along +Z from the ring, with orange and white stripes.
    {
        beginRange(out.windsock);
        MeshBuilder b(out.mesh);
        const int rings = 10, segs = 10;
        for (int i = 0; i < rings; ++i) {
            float t0 = static_cast<float>(i) / rings, t1 = static_cast<float>(i + 1) / rings;
            b.color = packColor((i / 2) % 2 ? Vec3{0.88f, 0.86f, 0.80f} : Vec3{0.86f, 0.30f, 0.04f}, MatFabric);
            b.cylinder({0, 0, 3.4f * t0}, {0, 0, 3.4f * t1}, lerpf(0.45f, 0.20f, t0), lerpf(0.45f, 0.20f, t1), segs, false, false);
        }
        endRange(out.windsock, 4.0f);
    }
    // Generic torn panel for breakup fragments.
    {
        beginRange(out.panel);
        MeshBuilder b(out.mesh);
        b.color = packColor({0.55f, 0.56f, 0.58f}, MatMetal);
        const Vec3 p[6] = {{-0.55f, 0.02f, -0.4f}, {0.1f, 0.06f, -0.52f}, {0.6f, -0.03f, -0.2f}, {0.48f, 0.05f, 0.42f}, {-0.2f, -0.02f, 0.5f}, {-0.62f, 0.04f, 0.1f}};
        Vec3 c{0.0f, 0.1f, 0.0f};
        for (int i = 0; i < 6; ++i) { b.tri(c, p[(i + 1) % 6], p[i]); b.tri(c, p[i], p[(i + 1) % 6]); }
        b.color = packColor({0.30f, 0.32f, 0.28f}, MatMetal);
        b.box({-0.05f, 0.0f, 0.0f}, {0.45f, 0.035f, 0.03f});
        b.box({0.1f, 0.0f, 0.1f}, {0.03f, 0.035f, 0.36f});
        endRange(out.panel, 0.9f);
    }
    // Rocket in flight: body along -Z with fins.
    {
        beginRange(out.rocket);
        MeshBuilder b(out.mesh);
        b.color = packColor({0.20f, 0.22f, 0.20f}, MatMetal);
        const Vec2 prof[] = {{0.0f, 0.0f}, {0.10f, 0.045f}, {0.24f, 0.06f}, {1.25f, 0.06f}, {1.3f, 0.04f}};
        b.lathe({0, 0, -0.65f}, {0, 0, 1}, prof, 5, 8);
        b.color = packColor({0.12f, 0.12f, 0.12f}, MatMetal);
        for (int i = 0; i < 4; ++i) {
            float a = static_cast<float>(i) * kHalfPi + 0.785f;
            Vec3 r{std::cos(a), std::sin(a), 0.0f};
            b.quad(r * 0.06f + Vec3{0, 0, 0.35f}, r * 0.19f + Vec3{0, 0, 0.55f}, r * 0.19f + Vec3{0, 0, 0.65f}, r * 0.06f + Vec3{0, 0, 0.65f});
            b.quad(r * 0.06f + Vec3{0, 0, 0.65f}, r * 0.19f + Vec3{0, 0, 0.65f}, r * 0.19f + Vec3{0, 0, 0.55f}, r * 0.06f + Vec3{0, 0, 0.35f});
        }
        endRange(out.rocket, 0.8f);
    }
    // Engine block for breakup debris.
    {
        beginRange(out.engineBlock);
        MeshBuilder b(out.mesh);
        b.color = packColor({0.10f, 0.10f, 0.105f}, MatMetal);
        b.cylinder({0, 0, -0.55f}, {0, 0, 0.55f}, 0.42f, 0.38f, 10, true, true);
        b.color = packColor({0.16f, 0.15f, 0.14f}, MatMetal);
        for (int i = 0; i < 9; ++i) {
            float a = static_cast<float>(i) * kTwoPi / 9.0f;
            Vec3 r{std::cos(a), std::sin(a), 0.0f};
            b.cylinder(r * 0.36f + Vec3{0, 0, -0.1f}, r * 0.62f + Vec3{0, 0, -0.1f}, 0.11f, 0.09f, 6, false, true);
        }
        endRange(out.engineBlock, 0.8f);
    }
}

void buildTreeMeshes(MeshData& mesh, MeshRange ranges[2][3]) {
    auto begin = [&](MeshRange& r) { r.firstIndex = static_cast<uint32_t>(mesh.indices.size()); };
    auto end = [&](MeshRange& r, float radius, size_t firstVertex, Vec3 crownCenter, float spherize) {
        r.indexCount = static_cast<uint32_t>(mesh.indices.size()) - r.firstIndex;
        r.radius = radius;
        // Blend the crown normals toward a sphere around the crown for soft shading.
        for (size_t i = firstVertex; i < mesh.vertices.size(); ++i) {
            Vertex& v = mesh.vertices[i];
            if ((v.color >> 24) != MatFoliage) continue;
            Vec3 n{v.nx, v.ny, v.nz};
            Vec3 out = normalizeOr(Vec3{v.px, v.py, v.pz} - crownCenter, n);
            n = normalize(lerp(n, out, spherize));
            v.nx = n.x; v.ny = n.y; v.nz = n.z;
        }
    };
    Vec3 bark{0.16f, 0.12f, 0.08f};
    // The crown color is white here; the instance tint and the shader provide the actual greens.
    // The red channel carries a baked occlusion term (dark inside and below).
    auto crownColor = [](float occlusion) { return packColor({occlusion, 1.0f, 1.0f}, MatFoliage); };
    // --- Broadleaf (about 9 m tall at scale 1) ---
    for (int lod = 0; lod < 3; ++lod) {
        size_t fv = mesh.vertices.size();
        begin(ranges[0][lod]);
        MeshBuilder b(mesh);
        if (lod < 2) {
            b.color = packColor(bark, MatWood);
            b.cylinder({0, 0, 0}, {0, 4.2f, 0}, 0.34f, 0.2f, lod == 0 ? 7 : 4, false, false);
        }
        if (lod == 0) {
            const Vec3 centers[5] = {{0.0f, 6.1f, 0.0f}, {1.5f, 5.2f, 0.6f}, {-1.3f, 5.4f, -0.9f}, {0.3f, 5.0f, -1.6f}, {-0.6f, 7.1f, 0.9f}};
            const Vec3 radii[5] = {{2.9f, 2.6f, 2.9f}, {2.1f, 1.8f, 2.0f}, {2.2f, 1.9f, 2.1f}, {1.9f, 1.7f, 2.0f}, {1.8f, 1.6f, 1.8f}};
            for (int i = 0; i < 5; ++i) {
                b.color = crownColor(0.85f);
                b.ellipsoid(centers[i], radii[i], 6, 9);
            }
        } else if (lod == 1) {
            b.color = crownColor(0.85f);
            b.ellipsoid({0.0f, 5.9f, 0.0f}, {3.4f, 3.0f, 3.4f}, 4, 7);
        } else {
            b.color = crownColor(0.85f);
            b.ellipsoid({0.0f, 5.2f, 0.0f}, {3.4f, 3.7f, 3.4f}, 3, 5);
        }
        // Bake a simple vertical occlusion gradient into the crown.
        for (size_t i = fv; i < mesh.vertices.size(); ++i) {
            Vertex& v = mesh.vertices[i];
            if ((v.color >> 24) != MatFoliage) continue;
            float occ = saturate(0.35f + 0.65f * (v.py - 3.0f) / 5.0f);
            v.color = crownColor(occ);
        }
        end(ranges[0][lod], 9.5f, fv, {0.0f, 5.2f, 0.0f}, 0.75f);
    }
    // --- Conifer (about 13 m tall at scale 1) ---
    for (int lod = 0; lod < 3; ++lod) {
        size_t fv = mesh.vertices.size();
        begin(ranges[1][lod]);
        MeshBuilder b(mesh);
        if (lod < 2) {
            b.color = packColor(bark, MatWood);
            b.cylinder({0, 0, 0}, {0, 5.0f, 0}, 0.26f, 0.16f, lod == 0 ? 6 : 4, false, false);
        }
        int tiers = lod == 0 ? 4 : (lod == 1 ? 2 : 1);
        int segs = lod == 0 ? 9 : (lod == 1 ? 6 : 5);
        for (int t = 0; t < tiers; ++t) {
            float f0 = static_cast<float>(t) / static_cast<float>(tiers);
            float y0 = 1.6f + 9.2f * f0, y1 = minf(y0 + 11.4f / static_cast<float>(tiers) * 1.45f, 13.0f);
            float r = 2.9f * (1.0f - 0.72f * f0);
            b.color = crownColor(0.45f + 0.5f * f0);
            b.cylinder({0, y0, 0}, {0, y1, 0}, r, 0.03f, segs, true, false);
        }
        end(ranges[1][lod], 13.5f, fv, {0.0f, 6.0f, 0.0f}, 0.35f);
    }
}

} // namespace bw
