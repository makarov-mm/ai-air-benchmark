#include "TextureGen.h"
#include <cmath>
#include <algorithm>

namespace bw {

namespace {

inline uint8_t ToU8(float v) noexcept {
    return static_cast<uint8_t>(Clamp(v * 255.0f + 0.5f, 0.0f, 255.0f));
}

inline void SetPixel(Texture2DData& tex, int x, int y, float r, float g, float b, float a = 1.0f) noexcept {
    if (x < 0 || y < 0 || x >= tex.width || y >= tex.height) return;
    size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(tex.width) + static_cast<size_t>(x)) * 4u;
    tex.rgba[idx + 0] = ToU8(r);
    tex.rgba[idx + 1] = ToU8(g);
    tex.rgba[idx + 2] = ToU8(b);
    tex.rgba[idx + 3] = ToU8(a);
}

inline void BlendPixel(Texture2DData& tex, int x, int y, float r, float g, float b, float alpha) noexcept {
    if (x < 0 || y < 0 || x >= tex.width || y >= tex.height || alpha <= 0.0f) return;
    size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(tex.width) + static_cast<size_t>(x)) * 4u;
    float a = Saturate(alpha);
    float dr = static_cast<float>(tex.rgba[idx + 0]) / 255.0f;
    float dg = static_cast<float>(tex.rgba[idx + 1]) / 255.0f;
    float db = static_cast<float>(tex.rgba[idx + 2]) / 255.0f;
    tex.rgba[idx + 0] = ToU8(Lerp(dr, r, a));
    tex.rgba[idx + 1] = ToU8(Lerp(dg, g, a));
    tex.rgba[idx + 2] = ToU8(Lerp(db, b, a));
}

// Derive tangent-space normal map from a scalar height buffer
void BuildNormalFromHeight(const std::vector<float>& h, int w, int ht, float strength, Texture2DData& outNorm) {
    outNorm.width = w;
    outNorm.height = ht;
    outNorm.srgb = false;
    outNorm.rgba.resize(static_cast<size_t>(w * ht * 4));
    for (int y = 0; y < ht; ++y) {
        int ym = (y - 1 + ht) % ht;
        int yp = (y + 1) % ht;
        for (int x = 0; x < w; ++x) {
            int xm = (x - 1 + w) % w;
            int xp = (x + 1) % w;
            float dx = (h[static_cast<size_t>(y * w + xp)] - h[static_cast<size_t>(y * w + xm)]) * strength;
            float dy = (h[static_cast<size_t>(yp * w + x)] - h[static_cast<size_t>(ym * w + x)]) * strength;
            Vec3 n = Normalize({-dx, -dy, 1.0f});
            SetPixel(outNorm, x, y, n.x * 0.5f + 0.5f, n.y * 0.5f + 0.5f, n.z * 0.5f + 0.5f, 1.0f);
        }
    }
}

// Draw player's fictional emblem: white 4-point compass star inside a navy circle
void DrawCompassStarEmblem(Texture2DData& alb, Texture2DData& orm, float cx, float cy, float radius) {
    int x0 = std::max(0, static_cast<int>(cx - radius - 2));
    int x1 = std::min(alb.width - 1, static_cast<int>(cx + radius + 2));
    int y0 = std::max(0, static_cast<int>(cy - radius - 2));
    int y1 = std::min(alb.height - 1, static_cast<int>(cy + radius + 2));

    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            float dx = (static_cast<float>(x) - cx) / radius;
            float dy = (static_cast<float>(y) - cy) / radius;
            float r = std::sqrt(dx * dx + dy * dy);
            if (r > 1.04f) continue;

            float circleA = 1.0f - SmoothStep(0.95f, 1.02f, r);
            // White ring border + deep navy disk + crisp 4-point compass star
            float rAx = std::fabs(dx), rAy = std::fabs(dy);
            // Main N/S/E/W compass points + smaller diagonal points
            float starMain = 1.0f - SmoothStep(0.18f, 0.22f, std::min(rAx + rAy * 0.25f, rAy + rAx * 0.25f) + r * 0.04f);
            if (r > 0.86f) starMain = 0.0f;
            // Clean sharp 4-point star equation: (|x| + |y|) with pinched concave sides
            float dStar = (rAx * rAy * 3.8f + (rAx + rAy) * 0.52f);
            float inStar = (r < 0.88f) ? (1.0f - SmoothStep(0.42f, 0.47f, dStar)) : 0.0f;
            float inRing = SmoothStep(0.86f, 0.90f, r) * (1.0f - SmoothStep(0.94f, 0.98f, r));
            float whiteMask = Saturate(std::max({inStar, inRing, starMain * 0.0f}));

            Vec3 navy{0.07f, 0.13f, 0.26f};
            Vec3 white{0.93f, 0.93f, 0.90f};
            Vec3 col = Lerp(navy, white, whiteMask);
            BlendPixel(alb, x, y, col.x, col.y, col.z, circleA);
            // Painted matte finish over bare metal
            BlendPixel(orm, x, y, 1.0f, 0.44f, 0.04f, circleA);
        }
    }
}

// Draw opponent's fictional emblem: orange diamond with narrow dark border
void DrawOrangeDiamondEmblem(Texture2DData& alb, Texture2DData& orm, float cx, float cy, float radius) {
    int x0 = std::max(0, static_cast<int>(cx - radius - 2));
    int x1 = std::min(alb.width - 1, static_cast<int>(cx + radius + 2));
    int y0 = std::max(0, static_cast<int>(cy - radius - 2));
    int y1 = std::min(alb.height - 1, static_cast<int>(cy + radius + 2));

    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            float dx = std::fabs(static_cast<float>(x) - cx) / radius;
            float dy = std::fabs(static_cast<float>(y) - cy) / radius;
            float manh = dx + dy;
            if (manh > 1.06f) continue;

            float outerA = 1.0f - SmoothStep(0.96f, 1.04f, manh);
            float innerOrange = 1.0f - SmoothStep(0.76f, 0.82f, manh);
            Vec3 darkBorder{0.10f, 0.10f, 0.11f};
            Vec3 orange{0.92f, 0.36f, 0.06f};
            Vec3 col = Lerp(darkBorder, orange, innerOrange);
            BlendPixel(alb, x, y, col.x, col.y, col.z, outerA);
            BlendPixel(orm, x, y, 1.0f, 0.46f, 0.04f, outerA);
        }
    }
}

// Draw crisp blocky stencil digit ('0', '7', '1', '3', '6', '8') into albedo texture
void DrawBlockDigit(Texture2DData& tex, char digit, float cx, float cy, float w, float h,
                    const Vec3& color, float alpha = 1.0f, bool flipY = false) {
    // 5x7 crisp stencil masks for digits
    static const char* kMask0[7] = {"01110","11011","11011","11011","11011","11011","01110"};
    static const char* kMask1[7] = {"00110","01110","00110","00110","00110","00110","01111"};
    static const char* kMask3[7] = {"11110","00011","00011","01110","00011","00011","11110"};
    static const char* kMask6[7] = {"01110","11000","11000","11110","11011","11011","01110"};
    static const char* kMask7[7] = {"11111","00011","00110","00110","01100","01100","01100"};
    static const char* kMask8[7] = {"01110","11011","11011","01110","11011","11011","01110"};

    const char** mask = kMask0;
    if (digit == '1') mask = kMask1;
    else if (digit == '3') mask = kMask3;
    else if (digit == '6') mask = kMask6;
    else if (digit == '7') mask = kMask7;
    else if (digit == '8') mask = kMask8;

    int x0 = std::max(0, static_cast<int>(cx - w * 0.5f));
    int x1 = std::min(tex.width - 1, static_cast<int>(cx + w * 0.5f));
    int y0 = std::max(0, static_cast<int>(cy - h * 0.5f));
    int y1 = std::min(tex.height - 1, static_cast<int>(cy + h * 0.5f));

    for (int y = y0; y <= y1; ++y) {
        float v = (static_cast<float>(y) - (cy - h * 0.5f)) / h;
        if (flipY) v = 1.0f - v;
        int r = std::clamp(static_cast<int>(v * 7.0f), 0, 6);
        for (int x = x0; x <= x1; ++x) {
            float u = (static_cast<float>(x) - (cx - w * 0.5f)) / w;
            int c = std::clamp(static_cast<int>(u * 5.0f), 0, 4);
            if (mask[r][c] == '1') {
                BlendPixel(tex, x, y, color.x, color.y, color.z, alpha);
            }
        }
    }
}

} // namespace

// ============================================================================
// Aircraft PBR Livery Atlas Layout (1024x1024):
//   v in [0.00..0.50]: Fuselage wrap (u=0..1 nose->tail, v=0.00 belly, 0.25 side, 0.50 dorsal spine!)
//   v in [0.50..0.78]: Wing upper & lower surfaces (u=0..1 root->tip, v=0.50..0.64 upper, 0.64..0.78 lower)
//   v in [0.78..0.90]: Tail surfaces & vertical fin (u=0..1 leading->trailing, v=0.78..0.90 root->tip)
//   v in [0.90..1.00]: Spinner / engine cowling ring / tires / struts / canopy frame
// ============================================================================
MaterialTextureSet GenerateAircraftTextures(AircraftType type, uint64_t seed) {
    constexpr int W = 1024;
    constexpr int H = 1024;
    MaterialTextureSet set;
    set.albedo = {W, H, true,  std::vector<uint8_t>(static_cast<size_t>(W * H * 4), 255u)};
    set.orm    = {W, H, false, std::vector<uint8_t>(static_cast<size_t>(W * H * 4), 255u)};
    std::vector<float> heightMap(static_cast<size_t>(W * H), 0.5f);

    uint32_t s32 = static_cast<uint32_t>(seed + static_cast<uint64_t>(type) * 997ULL);

    for (int y = 0; y < H; ++y) {
        float v = static_cast<float>(y) / static_cast<float>(H);
        for (int x = 0; x < W; ++x) {
            float u = static_cast<float>(x) / static_cast<float>(W);

            // Brushed metal grain & panel-by-panel roughness variation
            float brushed = (noise::Value2D(u * 280.0f, v * 48.0f, s32 + 11u) - 0.5f) * 0.08f;
            float panelIdX = std::floor(u * 16.0f);
            float panelIdY = std::floor(v * 14.0f);
            float panelVar = (noise::Hash2D(static_cast<int>(panelIdX), static_cast<int>(panelIdY), s32 + 29u) - 0.5f) * 0.12f;
            float dirtN = noise::Fbm2D(u * 14.0f, v * 14.0f, 4, s32 + 73u);

            // Panel seams & flush rivet rows
            float fu = std::fmod(u * 16.0f, 1.0f);
            float fv = std::fmod(v * 14.0f, 1.0f);
            bool onSeam = (fu < 0.022f || fv < 0.022f);
            float seamDepth = onSeam ? -0.35f : 0.0f;

            // Rivet dots parallel to seams
            float rivet = 0.0f;
            if ((fu > 0.055f && fu < 0.095f) || (fv > 0.055f && fv < 0.095f)) {
                float rPhase = std::fmod((fu < 0.10f ? v * 210.0f : u * 240.0f), 1.0f);
                if (rPhase > 0.35f && rPhase < 0.65f) rivet = -0.14f;
            }

            Vec3 col{0.75f, 0.77f, 0.79f};
            float rough = 0.34f;
            float metal = 0.82f;
            float ao = onSeam ? 0.72f : 1.0f;

            if (type == AircraftType::Kestrel) {
                // Brushed silver aluminum base
                col = Vec3{0.78f, 0.80f, 0.83f} + Vec3(brushed + panelVar * 0.45f);
                rough = Clamp(0.29f + panelVar * 0.75f + dirtN * 0.10f, 0.18f, 0.52f);
                metal = 0.88f;

                if (v < 0.50f) {
                    // Fuselage: yellow nose cowling ring (u < 0.115), navy upper spine (v > 0.34), red tail band (u in 0.76..0.84)
                    if (u < 0.115f) {
                        col = Vec3{0.93f, 0.73f, 0.10f};
                        rough = 0.38f;
                        metal = 0.08f;
                    } else if (u > 0.76f && u < 0.845f) {
                        col = Vec3{0.76f, 0.13f, 0.12f}; // Red tail band
                        rough = 0.42f;
                        metal = 0.06f;
                    } else if (v > 0.355f && u > 0.115f && u < 0.90f) {
                        col = Vec3{0.07f, 0.13f, 0.28f}; // Navy upper fuselage spine
                        rough = 0.40f + panelVar * 0.35f;
                        metal = 0.10f;
                    }
                    // Exhaust staining streaking aft from engine exhaust stacks (u in 0.14..0.38, v ~ 0.22..0.29)
                    if (u > 0.13f && u < 0.42f && std::fabs(v - 0.25f) < 0.065f) {
                        float streak = (1.0f - (u - 0.13f) / 0.29f) * (1.0f - std::fabs(v - 0.25f) / 0.065f);
                        float soot = Saturate(streak * (0.65f + 0.55f * dirtN));
                        col = Lerp(col, Vec3{0.11f, 0.10f, 0.09f}, soot * 0.78f);
                        rough = Lerp(rough, 0.82f, soot * 0.7f);
                        metal *= (1.0f - soot * 0.7f);
                    }
                } else if (v < 0.78f) {
                    // Wings: silver aluminum with navy wing tips (u > 0.84), chipped paint & oil streaks
                    if (u > 0.84f) {
                        col = Vec3{0.07f, 0.13f, 0.28f}; // Navy wing tips
                        rough = 0.42f;
                        metal = 0.08f;
                    }
                    // Subtle chipped leading-edge aluminum shine
                    if (v > 0.50f && v < 0.525f && dirtN > 0.58f) {
                        col = Vec3{0.86f, 0.88f, 0.90f};
                        rough = 0.24f;
                        metal = 0.92f;
                    }
                } else if (v < 0.90f) {
                    // Tail fin & horizontal stabilizer: silver with navy dorsal tip & red band continuity
                    if (v > 0.865f) {
                        col = Vec3{0.07f, 0.13f, 0.28f};
                        rough = 0.42f;
                        metal = 0.08f;
                    }
                } else {
                    // Utility strip (v >= 0.90): u<0.33 yellow spinner, 0.33..0.66 rubber tire/exhaust dark, >0.66 struts/canopy frame
                    if (u < 0.33f) {
                        col = Vec3{0.94f, 0.74f, 0.10f};
                        rough = 0.34f;
                        metal = 0.10f;
                    } else if (u < 0.66f) {
                        col = Vec3{0.11f, 0.11f, 0.12f};
                        rough = 0.86f;
                        metal = 0.05f;
                    } else {
                        col = Vec3{0.34f, 0.36f, 0.39f};
                        rough = 0.42f;
                        metal = 0.78f;
                    }
                }
            } else if (type == AircraftType::Viper) {
                // Dark olive upper surfaces, pale gray underside, orange nose, two diagonal white tail stripes
                Vec3 olive = Vec3{0.18f, 0.22f, 0.14f} + Vec3(panelVar * 0.22f + (dirtN - 0.5f) * 0.06f);
                Vec3 paleGray = Vec3{0.64f, 0.68f, 0.70f} + Vec3(panelVar * 0.18f);
                Vec3 orange = Vec3{0.92f, 0.36f, 0.06f};

                if (v < 0.50f) {
                    bool upper = (v > 0.22f);
                    col = upper ? olive : paleGray;
                    rough = Clamp(0.54f + panelVar * 0.45f + dirtN * 0.12f, 0.35f, 0.76f);
                    metal = 0.12f;
                    if (u < 0.135f) {
                        col = orange;
                        rough = 0.40f;
                        metal = 0.08f;
                    }
                    // Exhaust staining
                    if (u > 0.14f && u < 0.40f && std::fabs(v - 0.24f) < 0.06f) {
                        float soot = Saturate((1.0f - (u - 0.14f) / 0.26f) * (1.0f - std::fabs(v - 0.24f) / 0.06f));
                        col = Lerp(col, Vec3{0.08f, 0.08f, 0.08f}, soot * 0.75f);
                        rough = Lerp(rough, 0.86f, soot * 0.7f);
                    }
                } else if (v < 0.78f) {
                    bool upperWing = (v < 0.64f);
                    col = upperWing ? olive : paleGray;
                    rough = Clamp(0.56f + panelVar * 0.45f, 0.36f, 0.78f);
                    metal = 0.14f;
                    // Chipped aluminum wear along wing root
                    if (u < 0.14f && dirtN > 0.62f) {
                        col = Vec3{0.72f, 0.74f, 0.76f};
                        rough = 0.30f;
                        metal = 0.85f;
                    }
                } else if (v < 0.90f) {
                    col = olive;
                    rough = 0.54f;
                    metal = 0.10f;
                    // Two crisp diagonal white tail stripes!
                    float diag = (u * 1.15f + (v - 0.78f) * 3.8f);
                    if ((diag > 0.48f && diag < 0.60f) || (diag > 0.72f && diag < 0.84f)) {
                        col = Vec3{0.92f, 0.92f, 0.88f};
                        rough = 0.46f;
                    }
                } else {
                    if (u < 0.33f) {
                        col = orange; rough = 0.36f; metal = 0.08f; // Orange spinner
                    } else if (u < 0.66f) {
                        col = Vec3{0.10f, 0.10f, 0.11f}; rough = 0.86f; metal = 0.05f;
                    } else {
                        col = Vec3{0.26f, 0.29f, 0.25f}; rough = 0.48f; metal = 0.55f;
                    }
                }
            } else {
                // Manta M-2: Blue-gray camouflage, orange engine rings, white chevrons on twin tail fins
                float camoN = noise::Fbm2D(u * 4.5f, v * 4.5f, 3, s32 + 311u);
                Vec3 blueGrayDark  = Vec3{0.23f, 0.29f, 0.35f} + Vec3(panelVar * 0.18f);
                Vec3 blueGrayLight = Vec3{0.34f, 0.41f, 0.47f} + Vec3(panelVar * 0.18f);
                Vec3 underside     = Vec3{0.58f, 0.64f, 0.68f};
                Vec3 camo = Lerp(blueGrayDark, blueGrayLight, SmoothStep(0.42f, 0.58f, camoN));
                Vec3 orange = Vec3{0.93f, 0.38f, 0.06f};

                if (v < 0.50f) {
                    col = (v > 0.20f) ? camo : underside;
                    rough = Clamp(0.52f + panelVar * 0.4f + dirtN * 0.12f, 0.34f, 0.76f);
                    metal = 0.16f;
                } else if (v < 0.78f) {
                    bool upperWing = (v < 0.64f);
                    col = upperWing ? camo : underside;
                    rough = Clamp(0.54f + panelVar * 0.4f, 0.34f, 0.76f);
                    metal = 0.16f;
                } else if (v < 0.90f) {
                    col = blueGrayDark;
                    rough = 0.52f;
                    metal = 0.14f;
                    // Bold white chevron on twin tail fins!
                    float tv = (v - 0.78f) / 0.12f; // 0..1 vertical along fin
                    float chevDist = std::fabs((u - 0.42f) - std::fabs(tv - 0.50f) * 0.65f);
                    if (chevDist < 0.055f && tv > 0.16f && tv < 0.84f) {
                        col = Vec3{0.93f, 0.93f, 0.90f};
                        rough = 0.45f;
                    }
                } else {
                    if (u < 0.33f) {
                        col = orange; rough = 0.38f; metal = 0.10f; // Orange engine cowling rings
                    } else if (u < 0.66f) {
                        col = Vec3{0.11f, 0.11f, 0.12f}; rough = 0.86f; metal = 0.05f;
                    } else {
                        col = Vec3{0.30f, 0.35f, 0.40f}; rough = 0.44f; metal = 0.65f;
                    }
                }
            }

            if (onSeam) col = col * 0.74f;
            else if (rivet < 0.0f) col = col * 0.88f;

            SetPixel(set.albedo, x, y, col.x, col.y, col.z, 1.0f);
            SetPixel(set.orm, x, y, ao, rough, metal, 0.0f);
            heightMap[static_cast<size_t>(y * W + x)] = 0.5f + seamDepth + rivet + brushed * 0.4f;
        }
    }

    // Stamp crisp fictional emblems & Kestrel white number '07' onto fuselage & wings!
    if (type == AircraftType::Kestrel) {
        // White compass star inside navy circle on fuselage flank & upper wing
        DrawCompassStarEmblem(set.albedo, set.orm, 0.58f * W, 0.25f * H, 42.0f);
        DrawCompassStarEmblem(set.albedo, set.orm, 0.62f * W, 0.57f * H, 44.0f);
        // White number '07' clearly visible on rear fuselage ahead of red tail band!
        DrawBlockDigit(set.albedo, '0', 0.675f * W, 0.25f * H, 32.0f, 52.0f, {0.95f, 0.95f, 0.92f}, 0.96f);
        DrawBlockDigit(set.albedo, '7', 0.718f * W, 0.25f * H, 32.0f, 52.0f, {0.95f, 0.95f, 0.92f}, 0.96f);
    } else if (type == AircraftType::Viper) {
        DrawOrangeDiamondEmblem(set.albedo, set.orm, 0.58f * W, 0.26f * H, 40.0f);
        DrawOrangeDiamondEmblem(set.albedo, set.orm, 0.60f * W, 0.57f * H, 42.0f);
    } else {
        DrawOrangeDiamondEmblem(set.albedo, set.orm, 0.56f * W, 0.27f * H, 44.0f);
        DrawOrangeDiamondEmblem(set.albedo, set.orm, 0.64f * W, 0.57f * H, 48.0f);
    }

    BuildNormalFromHeight(heightMap, W, H, 1.8f, set.normal);
    return set;
}

// ============================================================================
// Runway Asphalt Texture (512 x 2048):
//   u in [0..1] = East [-22..+22 m] across 44 m width
//   v in [0..1] = North [-800..+800 m] along 1,600 m length (v=0 south end '36', v=1 north end '18')
// ============================================================================
MaterialTextureSet GenerateRunwayTextures(uint64_t seed) {
    constexpr int W = 512;
    constexpr int H = 2048;
    MaterialTextureSet set;
    set.albedo = {W, H, true,  std::vector<uint8_t>(static_cast<size_t>(W * H * 4), 255u)};
    set.orm    = {W, H, false, std::vector<uint8_t>(static_cast<size_t>(W * H * 4), 255u)};
    std::vector<float> heightMap(static_cast<size_t>(W * H), 0.5f);
    uint32_t s32 = static_cast<uint32_t>(seed + 4242u);

    for (int y = 0; y < H; ++y) {
        float v = static_cast<float>(y) / static_cast<float>(H); // 0 = south (-800m), 1 = north (+800m)
        float northM = (v - 0.5f) * kRunwayLength;
        for (int x = 0; x < W; ++x) {
            float u = static_cast<float>(x) / static_cast<float>(W);
            float eastM = (u - 0.5f) * kRunwayWidth;

            // Clean uniform weathered dark charcoal asphalt (world-space isotropic grain applied in pbr.frag!)
            float gentleVar = noise::Fbm2D(u * 4.0f, v * 16.0f, 3, s32);
            float baseG  = 0.145f + (gentleVar - 0.5f) * 0.025f;
            Vec3 col{baseG, baseG * 1.01f, baseG * 1.03f};
            float rough = Clamp(0.80f + (0.5f - gentleVar) * 0.12f, 0.62f, 0.92f);

            // Dark rubber tire streaks leading toward the runway numbers (visible right in front of Kestrel on frame 1!)
            float distFromCenter = std::fabs(eastM);
            float touchdownSouth = SmoothStep(-785.0f, -680.0f, northM) * (1.0f - SmoothStep(-440.0f, -200.0f, northM));
            float touchdownNorth = SmoothStep( 200.0f,  440.0f, northM) * (1.0f - SmoothStep( 680.0f,  785.0f, northM));
            float streakZone = std::max(touchdownSouth, touchdownNorth);
            float wheelTracks = std::exp(-std::pow((distFromCenter - 2.1f) / 1.4f, 2.0f)) +
                                0.55f * std::exp(-std::pow((distFromCenter - 4.8f) / 1.6f, 2.0f));
            float streakN = noise::Fbm2D(u * 18.0f, v * 6.0f, 3, s32 + 99u);
            float rubber = Saturate(streakZone * wheelTracks * (0.55f + 0.65f * streakN));
            col = Lerp(col, Vec3{0.042f, 0.042f, 0.046f}, rubber * 0.80f);
            rough = Lerp(rough, 0.56f, rubber * 0.5f);

            // Solid painted white edge stripes
            float paint = 0.0f;
            if (std::fabs(distFromCenter - 20.4f) < 0.55f && std::fabs(northM) < 792.0f) {
                paint = 0.92f;
            }
            // Threshold piano-key bars at both ends (north in [-792..-752] and [+752..+792])
            if (std::fabs(northM) > 752.0f && std::fabs(northM) < 790.0f && distFromCenter < 18.5f) {
                float barPhase = std::fmod(distFromCenter, 3.0f);
                if (barPhase > 0.7f && barPhase < 2.2f && distFromCenter > 1.2f) {
                    paint = 0.94f;
                }
            }
            // Dashed centerline (cleanly outside runway number zones [-600..+600]!)
            if (distFromCenter < 0.45f && std::fabs(northM) < 595.0f) {
                float dash = std::fmod(northM + 800.0f, 60.0f);
                if (dash < 34.0f) paint = 0.90f;
            }
            // Aiming point bars at +-520 m
            if (std::fabs(std::fabs(northM) - 520.0f) < 22.0f && std::fabs(distFromCenter - 8.5f) < 2.4f) {
                paint = 0.92f;
            }

            if (paint > 0.0f) {
                // Slightly weathered warm aviation runway paint
                float wear = Saturate(0.84f + 0.16f * gentleVar - rubber * 0.28f);
                col = Lerp(col, Vec3{0.89f, 0.88f, 0.83f}, paint * wear);
                rough = Lerp(rough, 0.68f, paint);
            }

            // Slight asphalt shoulder grass blend at extreme edge
            if (distFromCenter > 21.4f) {
                float edge = SmoothStep(21.4f, 22.0f, distFromCenter);
                col = Lerp(col, Vec3{0.22f, 0.25f, 0.16f}, edge * 0.7f);
            }

            SetPixel(set.albedo, x, y, col.x, col.y, col.z, 1.0f);
            SetPixel(set.orm, x, y, 1.0f, rough, 0.02f, 0.0f);
            heightMap[static_cast<size_t>(y * W + x)] = 0.5f + (gentleVar - 0.5f) * 0.10f;
        }
    }

    // Crisp runway numbers: '36' on south northbound end (around north = -715 m => v = 0.053),
    // and '18' inverted on north southbound end (around north = +715 m => v = 0.947)!
    // Player starts at north = -690 m facing north (+v), so place '36' at north = -655 m?
    // Wait: spec says "Place the player at (0, -690, 18) facing north... Dark tire streaks lead toward the runway numbers."
    // Putting '36' right ahead of the player at north = -630 m (v = 0.106) means on the VERY FIRST FRAME
    // looking ahead down the runway, the player sees the crisp painted '36' with dark tire streaks leading right toward it!
    // And '18' symmetrically at north = +630 m (v = 0.894)!
    Vec3 paintCol{0.90f, 0.89f, 0.84f};
    DrawBlockDigit(set.albedo, '3', W * 0.42f, H * 0.105f, W * 0.12f, H * 0.026f, paintCol, 0.88f, true);
    DrawBlockDigit(set.albedo, '6', W * 0.58f, H * 0.105f, W * 0.12f, H * 0.026f, paintCol, 0.88f, true);

    DrawBlockDigit(set.albedo, '8', W * 0.42f, H * 0.895f, W * 0.12f, H * 0.026f, paintCol, 0.88f, false);
    DrawBlockDigit(set.albedo, '1', W * 0.58f, H * 0.895f, W * 0.12f, H * 0.026f, paintCol, 0.88f, false);

    BuildNormalFromHeight(heightMap, W, H, 1.4f, set.normal);
    return set;
}

MaterialTextureSet GenerateWorldDetailTextures(uint64_t seed) {
    constexpr int W = 512;
    constexpr int H = 512;
    MaterialTextureSet set;
    set.albedo = {W, H, true,  std::vector<uint8_t>(static_cast<size_t>(W * H * 4), 255u)};
    set.orm    = {W, H, false, std::vector<uint8_t>(static_cast<size_t>(W * H * 4), 255u)};
    std::vector<float> heightMap(static_cast<size_t>(W * H), 0.5f);
    uint32_t s32 = static_cast<uint32_t>(seed + 7777u);

    for (int y = 0; y < H; ++y) {
        float v = static_cast<float>(y) / static_cast<float>(H);
        for (int x = 0; x < W; ++x) {
            float u = static_cast<float>(x) / static_cast<float>(W);
            // Truly isotropic seamless tileable 3D-torus-mapped detail texture (zero grid stripes!)
            float cu = std::cos(u * kTwoPi), su = std::sin(u * kTwoPi);
            float cv = std::cos(v * kTwoPi), sv = std::sin(v * kTwoPi);
            float f1 = noise::Fbm3D(cu * 2.2f + 4.0f, su * 2.2f + cv * 2.2f + 4.0f, sv * 2.2f + 4.0f, 3, s32);
            float f2 = noise::Fbm3D(cu * 6.5f - 2.0f, su * 6.5f - sv * 6.5f + 2.0f, cv * 6.5f + 2.0f, 2, s32 + 31u);
            float vMix = 0.88f + (f1 - 0.5f) * 0.18f + (f2 - 0.5f) * 0.10f;
            SetPixel(set.albedo, x, y, vMix, vMix, vMix, 1.0f);
            SetPixel(set.orm, x, y, 0.92f + 0.08f * f1, Clamp(0.72f + (0.5f - f1) * 0.25f, 0.45f, 0.95f), 0.0f, 0.0f);
            heightMap[static_cast<size_t>(y * W + x)] = 0.5f + (f1 - 0.5f) * 0.55f + (f2 - 0.5f) * 0.25f;
        }
    }
    BuildNormalFromHeight(heightMap, W, H, 2.4f, set.normal);
    return set;
}

Texture2DData GenerateParticleAtlas(uint64_t seed) {
    // 256x256 soft billowing multi-lobe cloud/smoke/fire puff sprite
    constexpr int W = 256;
    constexpr int H = 256;
    Texture2DData tex{W, H, false, std::vector<uint8_t>(static_cast<size_t>(W * H * 4), 0u)};
    uint32_t s32 = static_cast<uint32_t>(seed + 9123u);

    for (int y = 0; y < H; ++y) {
        float ny = (static_cast<float>(y) + 0.5f) / static_cast<float>(H) * 2.0f - 1.0f;
        for (int x = 0; x < W; ++x) {
            float nx = (static_cast<float>(x) + 0.5f) / static_cast<float>(W) * 2.0f - 1.0f;
            float r = std::sqrt(nx * nx + ny * ny);
            float n = noise::Fbm2D(nx * 2.6f + 3.1f, ny * 2.6f - 1.9f, 4, s32);
            float radial = 1.0f - SmoothStep(0.18f, 0.96f, r + (n - 0.5f) * 0.38f);
            // Soft hemispherical pseudo-normal shading baked into RGB for volumetric smoke look
            float shade = Clamp(0.68f + 0.32f * (-nx * 0.45f - ny * 0.65f + (n - 0.5f) * 0.4f), 0.35f, 1.0f);
            SetPixel(tex, x, y, shade, shade, shade, radial * radial);
        }
    }
    return tex;
}

Texture3DData GenerateCloudNoiseVolume3D(uint64_t seed) {
    // Tileable 64x64x64 3D Perlin-Worley cumulus noise volume:
    //   R = Low-freq billowing Perlin-Worley shape
    //   G = Medium-freq Worley FBM
    //   B = High-freq fine edge erosion Worley
    //   A = Extra wispy detail
    constexpr int N = 64;
    Texture3DData vol{N, N, N, std::vector<uint8_t>(static_cast<size_t>(N * N * N * 4), 0u)};
    uint32_t s32 = static_cast<uint32_t>(seed + 55101u);

    for (int z = 0; z < N; ++z) {
        float fz = static_cast<float>(z) / static_cast<float>(N);
        for (int y = 0; y < N; ++y) {
            float fy = static_cast<float>(y) / static_cast<float>(N);
            for (int x = 0; x < N; ++x) {
                float fx = static_cast<float>(x) / static_cast<float>(N);

                float w4  = noise::TileableWorley3D(fx, fy, fz, 4,  s32 + 1u);
                float w8  = noise::TileableWorley3D(fx, fy, fz, 8,  s32 + 17u);
                float w14 = noise::TileableWorley3D(fx, fy, fz, 14, s32 + 53u);

                float shape  = Saturate(w4 * 0.625f + w8 * 0.25f + w14 * 0.125f);
                float med    = Saturate(w8 * 0.70f + w14 * 0.30f);
                float fine   = w14;
                float curl   = Saturate(0.5f + 0.5f * std::sin((fx * 4.0f + w8) * kTwoPi));

                size_t idx = (static_cast<size_t>((z * N + y) * N + x)) * 4u;
                vol.rgba[idx + 0] = ToU8(shape);
                vol.rgba[idx + 1] = ToU8(med);
                vol.rgba[idx + 2] = ToU8(fine);
                vol.rgba[idx + 3] = ToU8(curl);
            }
        }
    }
    return vol;
}

} // namespace bw
