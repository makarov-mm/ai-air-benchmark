// BREAKWATER - procedural texture generation.
#include "render/textures.h"

#include <cmath>

#include "core/math.h"
#include "core/noise.h"
#include "core/util.h"

namespace bw {
namespace {

float tilingFbm2(float x, float y, int basePeriod, int octaves, float gain, uint32_t seed) {
    float sum = 0.0f, amp = 1.0f, norm = 0.0f;
    int period = basePeriod;
    for (int o = 0; o < octaves; ++o) {
        sum += gradientNoise2(x * static_cast<float>(period), y * static_cast<float>(period), seed + static_cast<uint32_t>(o) * 131u, period) * amp;
        norm += amp;
        amp *= gain;
        period *= 2;
    }
    return sum / norm;
}

float tilingFbm3(float x, float y, float z, int basePeriod, int octaves, float gain, uint32_t seed) {
    float sum = 0.0f, amp = 1.0f, norm = 0.0f;
    int period = basePeriod;
    for (int o = 0; o < octaves; ++o) {
        float p = static_cast<float>(period);
        sum += gradientNoise3(x * p, y * p, z * p, seed + static_cast<uint32_t>(o) * 173u, period) * amp;
        norm += amp;
        amp *= gain;
        period *= 2;
    }
    return sum / norm;
}

// Inverted cellular noise summed over octaves: 1 inside "bubbles", 0 on their borders.
float tilingCells3(float x, float y, float z, int basePeriod, int octaves, uint32_t seed) {
    float sum = 0.0f, amp = 1.0f, norm = 0.0f;
    int period = basePeriod;
    for (int o = 0; o < octaves; ++o) {
        float p = static_cast<float>(period);
        float d = worley3(x * p, y * p, z * p, seed + static_cast<uint32_t>(o) * 211u, period);
        sum += (1.0f - saturate(d * 1.25f)) * amp;
        norm += amp;
        amp *= 0.5f;
        period *= 2;
    }
    return sum / norm;
}

uint8_t toByte(float v) { return static_cast<uint8_t>(clampf(v, 0.0f, 1.0f) * 255.0f + 0.5f); }

} // namespace

void generateNoiseTexture(std::vector<uint8_t>& rgba) {
    const int n = kNoiseTexSize;
    rgba.resize(static_cast<size_t>(n) * n * 4);
    parallelFor(n, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            for (int x = 0; x < n; ++x) {
                float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(n);
                float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(n);
                float r = tilingFbm2(u, v, 4, 6, 0.55f, kWorldSeed + 11u) * 0.5f + 0.5f;
                float g = tilingFbm2(u, v, 8, 5, 0.5f, kWorldSeed + 23u) * 0.5f + 0.5f;
                float b = 1.0f - saturate(worley2(u * 16.0f, v * 16.0f, kWorldSeed + 37u, 16) * 1.3f);
                b = b * 0.65f + (1.0f - saturate(worley2(u * 48.0f, v * 48.0f, kWorldSeed + 41u, 48) * 1.3f)) * 0.35f;
                float a = tilingFbm2(u, v, 32, 4, 0.6f, kWorldSeed + 53u) * 0.5f + 0.5f;
                size_t i = (static_cast<size_t>(y) * n + static_cast<size_t>(x)) * 4;
                // Stretch the fractal values so that they use most of the 0..1 range.
                rgba[i + 0] = toByte((r - 0.5f) * 1.9f + 0.5f);
                rgba[i + 1] = toByte((g - 0.5f) * 1.9f + 0.5f);
                rgba[i + 2] = toByte(b);
                rgba[i + 3] = toByte((a - 0.5f) * 1.9f + 0.5f);
            }
        }
    });
}

void generateCloudNoise(std::vector<uint8_t>& rg) {
    const int n = kCloudNoiseSize;
    rg.resize(static_cast<size_t>(n) * n * n * 2);
    parallelFor(n, [&](int z0, int z1) {
        for (int z = z0; z < z1; ++z) {
            for (int y = 0; y < n; ++y) {
                for (int x = 0; x < n; ++x) {
                    float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(n);
                    float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(n);
                    float w = (static_cast<float>(z) + 0.5f) / static_cast<float>(n);
                    float fractal = tilingFbm3(u, v, w, 3, 4, 0.5f, kWorldSeed + 71u) * 0.5f + 0.5f;
                    float cells = tilingCells3(u, v, w, 3, 3, kWorldSeed + 83u);
                    // Billows: the smooth fractal is pushed outward by the cellular lumps.
                    float base = saturate((fractal * 0.55f + cells * 0.75f) - 0.18f);
                    float erosion = tilingCells3(u, v, w, 6, 3, kWorldSeed + 97u);
                    size_t i = ((static_cast<size_t>(z) * n + static_cast<size_t>(y)) * n + static_cast<size_t>(x)) * 2;
                    rg[i + 0] = toByte(base);
                    rg[i + 1] = toByte(erosion);
                }
            }
        }
    });
}

void generateCloudDetail(std::vector<uint8_t>& r) {
    const int n = kCloudDetailSize;
    r.resize(static_cast<size_t>(n) * n * n);
    parallelFor(n, [&](int z0, int z1) {
        for (int z = z0; z < z1; ++z) {
            for (int y = 0; y < n; ++y) {
                for (int x = 0; x < n; ++x) {
                    float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(n);
                    float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(n);
                    float w = (static_cast<float>(z) + 0.5f) / static_cast<float>(n);
                    float d = tilingCells3(u, v, w, 4, 3, kWorldSeed + 109u);
                    r[(static_cast<size_t>(z) * n + static_cast<size_t>(y)) * n + static_cast<size_t>(x)] = toByte(d);
                }
            }
        }
    });
}

void generateParticleAtlas(std::vector<uint8_t>& rgba) {
    const int n = kParticleAtlasSize;
    const int cell = n / kParticleCells;
    rgba.assign(static_cast<size_t>(n) * n * 4, 0);
    std::vector<float> height(static_cast<size_t>(cell) * cell);
    for (int c = 0; c < kParticleCells * kParticleCells; ++c) {
        int cx = (c % kParticleCells) * cell, cy = (c / kParticleCells) * cell;
        uint32_t seed = kWorldSeed + 1000u + static_cast<uint32_t>(c) * 7919u;
        Rng rng(seed);
        // Shard outlines: a few random half planes.
        float planeA[6], planeD[6];
        for (int k = 0; k < 6; ++k) {
            planeA[k] = (static_cast<float>(k) + rng.range(-0.35f, 0.35f)) * kTwoPi / 6.0f;
            planeD[k] = rng.range(0.38f, 0.78f);
        }
        // Spray droplets.
        float dropX[40], dropY[40], dropR[40];
        for (int k = 0; k < 40; ++k) {
            float a = rng.next01() * kTwoPi, rr = std::sqrt(rng.next01()) * 0.78f;
            dropX[k] = std::cos(a) * rr; dropY[k] = std::sin(a) * rr;
            dropR[k] = rng.range(0.025f, 0.085f);
        }
        std::vector<float> alpha(static_cast<size_t>(cell) * cell), thick(static_cast<size_t>(cell) * cell);
        for (int y = 0; y < cell; ++y) {
            for (int x = 0; x < cell; ++x) {
                float px = (static_cast<float>(x) + 0.5f) / static_cast<float>(cell) * 2.0f - 1.0f;
                float py = (static_cast<float>(y) + 0.5f) / static_cast<float>(cell) * 2.0f - 1.0f;
                float r = std::sqrt(px * px + py * py);
                float ang = std::atan2(py, px);
                float nz = fbm2(px * 2.2f + 17.0f, py * 2.2f - 5.0f, 5, 2.0f, 0.55f, seed);
                float nz2 = fbm2(px * 5.5f - 3.0f, py * 5.5f + 9.0f, 4, 2.0f, 0.5f, seed + 5u);
                float a = 0.0f, t = 0.0f;
                if (c <= CellSmoke3 || c == CellDust) {
                    // Billowing puff: soft disk whose edge is eroded by noise.
                    float edge = 0.72f + nz * 0.30f;
                    float body = saturate((edge - r) / 0.42f);
                    a = smoothstep(0.0f, 1.0f, body) * saturate(0.75f + nz2 * 0.5f);
                    t = body * (0.7f + nz2 * 0.6f);
                } else if (c == CellFlame0 || c == CellFlame1) {
                    float edge = 0.62f + nz * 0.36f + nz2 * 0.12f;
                    float body = saturate((edge - r) / 0.5f);
                    a = body * body;
                    t = body;
                } else if (c == CellGlow) {
                    a = std::exp(-r * r * 5.5f) * saturate((1.0f - r) * 4.0f);
                    t = a;
                } else if (c == CellSpray) {
                    for (int k = 0; k < 40; ++k) {
                        float d = std::sqrt(sqr(px - dropX[k]) + sqr(py - dropY[k]));
                        a = maxf(a, saturate(1.0f - d / dropR[k]));
                    }
                    a = smoothstep(0.0f, 0.7f, a);
                    a = maxf(a, 0.35f * saturate((0.8f + nz * 0.3f - r) / 0.5f) * saturate(0.5f + nz2));
                    t = a;
                } else if (c == CellFoam) {
                    float lace = 1.0f - saturate(worley2(px * 4.0f + 8.0f, py * 4.0f + 8.0f, seed) * 1.7f);
                    float body = saturate((0.8f + nz * 0.25f - r) / 0.3f);
                    a = body * saturate(0.25f + (1.0f - lace) * 1.2f + nz2 * 0.4f);
                    t = a;
                } else if (c == CellShard0 || c == CellShard1) {
                    float inside = 1.0f;
                    for (int k = 0; k < 6; ++k) {
                        float d = planeD[k] - (px * std::cos(planeA[k]) + py * std::sin(planeA[k]));
                        inside = minf(inside, saturate(d * 28.0f));
                    }
                    a = inside;
                    t = 0.6f + nz2 * 0.4f;
                } else if (c == CellCasing) {
                    float dx = absf(px) - 0.62f, dy = absf(py) - 0.2f;
                    float d = std::sqrt(sqr(maxf(dx, 0.0f)) + sqr(maxf(dy, 0.0f))) + minf(maxf(dx, dy), 0.0f);
                    a = saturate(-d * 22.0f + 0.5f);
                    t = 1.0f - absf(py) * 3.0f;
                } else if (c == CellRing) {
                    float band = 1.0f - saturate(absf(r - 0.74f + nz * 0.05f) / 0.14f);
                    a = band * band * saturate(0.6f + nz2 * 0.8f);
                    t = a;
                } else if (c == CellFireball) {
                    float edge = 0.74f + nz * 0.26f;
                    float body = saturate((edge - r) / 0.36f);
                    float veins = saturate(0.55f + nz2 * 1.4f);
                    a = smoothstep(0.0f, 1.0f, body);
                    t = body * veins;
                } else { // CellStar
                    float spikes = std::pow(absf(std::cos(ang * 2.0f)), 24.0f);
                    float core = std::exp(-r * r * 26.0f);
                    float rays = spikes * saturate(1.0f - r) * saturate(1.0f - r) * 0.8f;
                    a = saturate(core + rays);
                    t = a;
                }
                a *= saturate((1.0f - maxf(absf(px), absf(py))) * 12.0f); // never touch the cell border
                alpha[static_cast<size_t>(y) * cell + static_cast<size_t>(x)] = a;
                thick[static_cast<size_t>(y) * cell + static_cast<size_t>(x)] = saturate(t);
                height[static_cast<size_t>(y) * cell + static_cast<size_t>(x)] = saturate(t) * a;
            }
        }
        for (int y = 0; y < cell; ++y) {
            for (int x = 0; x < cell; ++x) {
                auto h = [&](int ix, int iy) {
                    ix = clampi(ix, 0, cell - 1); iy = clampi(iy, 0, cell - 1);
                    return height[static_cast<size_t>(iy) * cell + static_cast<size_t>(ix)];
                };
                float gx = (h(x + 2, y) - h(x - 2, y)) * 2.2f, gy = (h(x, y + 2) - h(x, y - 2)) * 2.2f;
                size_t i = (static_cast<size_t>(cy + y) * n + static_cast<size_t>(cx + x)) * 4;
                rgba[i + 0] = toByte(0.5f - gx);
                rgba[i + 1] = toByte(0.5f - gy);
                rgba[i + 2] = toByte(thick[static_cast<size_t>(y) * cell + static_cast<size_t>(x)]);
                rgba[i + 3] = toByte(alpha[static_cast<size_t>(y) * cell + static_cast<size_t>(x)]);
            }
        }
    }
}

} // namespace bw
