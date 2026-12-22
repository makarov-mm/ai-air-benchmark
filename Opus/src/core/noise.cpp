#include "core/noise.h"

namespace bw {
namespace {

int FloorToInt(float v) {
    const int i = static_cast<int>(v);
    return v < static_cast<float>(i) ? i - 1 : i;
}

Vec2 GradientAt(int x, int y, uint32_t seed) {
    static constexpr float kDiagonal = 0.70710678f;
    static constexpr float kNear = 0.92387953f;
    static constexpr float kFar = 0.38268343f;
    static constexpr Vec2 kGradients[16] = {
        {1, 0},          {kNear, kFar},   {kDiagonal, kDiagonal},   {kFar, kNear},   {0, 1},  {-kFar, kNear},
        {-kDiagonal, kDiagonal},   {-kNear, kFar},  {-1, 0}, {-kNear, -kFar}, {-kDiagonal, -kDiagonal}, {-kFar, -kNear},
        {0, -1},         {kFar, -kNear},  {kDiagonal, -kDiagonal},  {kNear, -kFar}};
    return kGradients[Hash(static_cast<uint32_t>(x), static_cast<uint32_t>(y), seed) >> 28];
}

}  // namespace

NoiseSample GradientNoiseD(Vec2 p, uint32_t seed) {
    const int ix = FloorToInt(p.x), iy = FloorToInt(p.y);
    const float fx = p.x - static_cast<float>(ix), fy = p.y - static_cast<float>(iy);
    const float ux = fx * fx * fx * (fx * (fx * 6.0f - 15.0f) + 10.0f);
    const float uy = fy * fy * fy * (fy * (fy * 6.0f - 15.0f) + 10.0f);
    const float dux = 30.0f * fx * fx * (fx * (fx - 2.0f) + 1.0f);
    const float duy = 30.0f * fy * fy * (fy * (fy - 2.0f) + 1.0f);
    const Vec2 ga = GradientAt(ix, iy, seed), gb = GradientAt(ix + 1, iy, seed);
    const Vec2 gc = GradientAt(ix, iy + 1, seed), gd = GradientAt(ix + 1, iy + 1, seed);
    const float va = ga.x * fx + ga.y * fy;
    const float vb = gb.x * (fx - 1.0f) + gb.y * fy;
    const float vc = gc.x * fx + gc.y * (fy - 1.0f);
    const float vd = gd.x * (fx - 1.0f) + gd.y * (fy - 1.0f);
    const float k = va - vb - vc + vd;
    constexpr float kScale = 1.41421356f;
    NoiseSample s;
    s.value = (va + ux * (vb - va) + uy * (vc - va) + ux * uy * k) * kScale;
    s.gradient = (ga + (gb - ga) * ux + (gc - ga) * uy + (ga - gb - gc + gd) * (ux * uy) +
                  Vec2{dux * (uy * k + vb - va), duy * (ux * k + vc - va)}) * kScale;
    return s;
}

float GradientNoise(Vec2 p, uint32_t seed) { return GradientNoiseD(p, seed).value; }

float GradientNoise3(Vec3 p, uint32_t seed) {
    const int ix = FloorToInt(p.x), iy = FloorToInt(p.y), iz = FloorToInt(p.z);
    const Vec3 f{p.x - static_cast<float>(ix), p.y - static_cast<float>(iy), p.z - static_cast<float>(iz)};
    const auto fade = [](float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); };
    const auto corner = [&](int cx, int cy, int cz) {
        const uint32_t h = Hash(Hash(static_cast<uint32_t>(ix + cx), static_cast<uint32_t>(iy + cy), seed),
                                static_cast<uint32_t>(iz + cz)) >> 28;
        const float x = f.x - static_cast<float>(cx), y = f.y - static_cast<float>(cy), z = f.z - static_cast<float>(cz);
        const float u = h < 8 ? x : y;
        const float v = h < 4 ? y : (h == 12 || h == 14 ? x : z);
        return ((h & 1u) ? -u : u) + ((h & 2u) ? -v : v);
    };
    const float ux = fade(f.x), uy = fade(f.y), uz = fade(f.z);
    const float a = Lerp(Lerp(corner(0, 0, 0), corner(1, 0, 0), ux), Lerp(corner(0, 1, 0), corner(1, 1, 0), ux), uy);
    const float b = Lerp(Lerp(corner(0, 0, 1), corner(1, 0, 1), ux), Lerp(corner(0, 1, 1), corner(1, 1, 1), ux), uy);
    return Lerp(a, b, uz);
}

float Fbm(Vec2 p, int octaves, uint32_t seed, float gain, float lacunarity) {
    float sum = 0.0f, amplitude = 1.0f, total = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += GradientNoise(p, seed + static_cast<uint32_t>(i) * 101u) * amplitude;
        total += amplitude;
        amplitude *= gain;
        p = Vec2{p.x * 0.8f - p.y * 0.6f, p.x * 0.6f + p.y * 0.8f} * lacunarity;
    }
    return sum / total;
}

float RidgedFbm(Vec2 p, int octaves, uint32_t seed, float gain, float lacunarity) {
    float sum = 0.0f, amplitude = 1.0f, total = 0.0f, weight = 1.0f;
    for (int i = 0; i < octaves; ++i) {
        float n = 1.0f - std::abs(GradientNoise(p, seed + static_cast<uint32_t>(i) * 131u));
        n *= n;
        sum += n * amplitude * weight;
        total += amplitude;
        weight = Saturate(n * 1.6f);
        amplitude *= gain;
        p = Vec2{p.x * 0.8f - p.y * 0.6f, p.x * 0.6f + p.y * 0.8f} * lacunarity;
    }
    return sum / total;
}

float ErodedFbm(Vec2 p, int octaves, uint32_t seed, float strength) {
    float sum = 0.0f, amplitude = 1.0f, total = 0.0f;
    Vec2 slope{};
    for (int i = 0; i < octaves; ++i) {
        const NoiseSample n = GradientNoiseD(p, seed + static_cast<uint32_t>(i) * 157u);
        slope += n.gradient * strength;
        sum += amplitude * n.value / (1.0f + Dot(slope, slope));
        total += amplitude;
        amplitude *= 0.5f;
        p = Vec2{p.x * 0.8f - p.y * 0.6f, p.x * 0.6f + p.y * 0.8f} * 2.0f;
    }
    return sum / total * 1.6f;
}

CellSample CellNoise(Vec2 p, uint32_t seed) {
    const int ix = FloorToInt(p.x), iy = FloorToInt(p.y);
    CellSample best{1e9f, 1e9f, 0};
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            const uint32_t h = Hash(static_cast<uint32_t>(ix + dx), static_cast<uint32_t>(iy + dy), seed);
            const Vec2 feature{static_cast<float>(ix + dx) + HashToUnit(h),
                               static_cast<float>(iy + dy) + HashToUnit(Hash(h))};
            const float d = Length(feature - p);
            if (d < best.nearest) {
                best.second = best.nearest;
                best.nearest = d;
                best.id = h;
            } else if (d < best.second) {
                best.second = d;
            }
        }
    }
    return best;
}

}  // namespace bw
