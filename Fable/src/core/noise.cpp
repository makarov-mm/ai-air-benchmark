// BREAKWATER - procedural noise implementation.
#include "core/noise.h"

namespace bw {

// Integer mixing function. The multipliers are the fractional parts of sqrt(2) and sqrt(3)
// scaled to 32 bits (both odd).
uint32_t hashU32(uint32_t x) {
    x ^= x >> 15;
    x *= 0x6A09E667u;
    x ^= x >> 13;
    x *= 0xBB67AE85u;
    x ^= x >> 16;
    return x;
}

uint32_t hash2(int x, int y, uint32_t seed) {
    uint32_t h = seed;
    h = hashU32(h ^ (static_cast<uint32_t>(x) * 0x3C6EF373u));
    h = hashU32(h ^ (static_cast<uint32_t>(y) * 0xA54FF53Bu));
    return h;
}

uint32_t hash3(int x, int y, int z, uint32_t seed) {
    uint32_t h = seed;
    h = hashU32(h ^ (static_cast<uint32_t>(x) * 0x3C6EF373u));
    h = hashU32(h ^ (static_cast<uint32_t>(y) * 0xA54FF53Bu));
    h = hashU32(h ^ (static_cast<uint32_t>(z) * 0x510E527Fu));
    return h;
}

static inline float fade(float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); }

static inline int wrapI(int v, int period) {
    if (period <= 0) return v;
    int m = v % period;
    return m < 0 ? m + period : m;
}

static inline int floorI(float v) {
    int i = static_cast<int>(v);
    return (static_cast<float>(i) > v) ? i - 1 : i;
}

static inline float grad2(uint32_t h, float dx, float dy) {
    // 8 evenly distributed unit directions.
    static const float gx[8] = {1.0f, 0.70710678f, 0.0f, -0.70710678f, -1.0f, -0.70710678f, 0.0f, 0.70710678f};
    static const float gy[8] = {0.0f, 0.70710678f, 1.0f, 0.70710678f, 0.0f, -0.70710678f, -1.0f, -0.70710678f};
    uint32_t i = (h >> 13) & 7u;
    return gx[i] * dx + gy[i] * dy;
}

float gradientNoise2(float x, float y, uint32_t seed, int period) {
    int ix = floorI(x), iy = floorI(y);
    float fx = x - static_cast<float>(ix), fy = y - static_cast<float>(iy);
    int x0 = wrapI(ix, period), x1 = wrapI(ix + 1, period);
    int y0 = wrapI(iy, period), y1 = wrapI(iy + 1, period);
    float n00 = grad2(hash2(x0, y0, seed), fx, fy);
    float n10 = grad2(hash2(x1, y0, seed), fx - 1.0f, fy);
    float n01 = grad2(hash2(x0, y1, seed), fx, fy - 1.0f);
    float n11 = grad2(hash2(x1, y1, seed), fx - 1.0f, fy - 1.0f);
    float u = fade(fx), v = fade(fy);
    return lerpf(lerpf(n00, n10, u), lerpf(n01, n11, u), v) * 1.41421356f;
}

static inline float grad3(uint32_t h, float dx, float dy, float dz) {
    // 12 edge directions of a cube (plus 4 repeats), selected by hash.
    switch ((h >> 11) & 15u) {
        case 0: return dx + dy;
        case 1: return -dx + dy;
        case 2: return dx - dy;
        case 3: return -dx - dy;
        case 4: return dx + dz;
        case 5: return -dx + dz;
        case 6: return dx - dz;
        case 7: return -dx - dz;
        case 8: return dy + dz;
        case 9: return -dy + dz;
        case 10: return dy - dz;
        case 11: return -dy - dz;
        case 12: return dx + dy;
        case 13: return -dx + dz;
        case 14: return -dy + dz;
        default: return dy - dz;
    }
}

float gradientNoise3(float x, float y, float z, uint32_t seed, int period) {
    int ix = floorI(x), iy = floorI(y), iz = floorI(z);
    float fx = x - static_cast<float>(ix), fy = y - static_cast<float>(iy), fz = z - static_cast<float>(iz);
    int x0 = wrapI(ix, period), x1 = wrapI(ix + 1, period);
    int y0 = wrapI(iy, period), y1 = wrapI(iy + 1, period);
    int z0 = wrapI(iz, period), z1 = wrapI(iz + 1, period);
    float u = fade(fx), v = fade(fy), w = fade(fz);
    float n000 = grad3(hash3(x0, y0, z0, seed), fx, fy, fz);
    float n100 = grad3(hash3(x1, y0, z0, seed), fx - 1.0f, fy, fz);
    float n010 = grad3(hash3(x0, y1, z0, seed), fx, fy - 1.0f, fz);
    float n110 = grad3(hash3(x1, y1, z0, seed), fx - 1.0f, fy - 1.0f, fz);
    float n001 = grad3(hash3(x0, y0, z1, seed), fx, fy, fz - 1.0f);
    float n101 = grad3(hash3(x1, y0, z1, seed), fx - 1.0f, fy, fz - 1.0f);
    float n011 = grad3(hash3(x0, y1, z1, seed), fx, fy - 1.0f, fz - 1.0f);
    float n111 = grad3(hash3(x1, y1, z1, seed), fx - 1.0f, fy - 1.0f, fz - 1.0f);
    float a = lerpf(lerpf(n000, n100, u), lerpf(n010, n110, u), v);
    float b = lerpf(lerpf(n001, n101, u), lerpf(n011, n111, u), v);
    return lerpf(a, b, w);
}

float fbm2(float x, float y, int octaves, float lacunarity, float gain, uint32_t seed) {
    float sum = 0.0f, amp = 1.0f, norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * gradientNoise2(x, y, seed + static_cast<uint32_t>(i) * 1013u);
        norm += amp;
        amp *= gain;
        x = x * lacunarity + 17.13f;
        y = y * lacunarity - 9.71f;
    }
    return norm > 0.0f ? sum / norm : 0.0f;
}

float fbm3(float x, float y, float z, int octaves, float lacunarity, float gain, uint32_t seed, int period) {
    float sum = 0.0f, amp = 1.0f, norm = 0.0f;
    int p = period;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * gradientNoise3(x, y, z, seed + static_cast<uint32_t>(i) * 1013u, p);
        norm += amp;
        amp *= gain;
        x *= lacunarity;
        y *= lacunarity;
        z *= lacunarity;
        if (p > 0) p = static_cast<int>(static_cast<float>(p) * lacunarity + 0.5f);
    }
    return norm > 0.0f ? sum / norm : 0.0f;
}

float ridged2(float x, float y, int octaves, float lacunarity, float gain, uint32_t seed) {
    float sum = 0.0f, amp = 1.0f, norm = 0.0f, weight = 1.0f;
    for (int i = 0; i < octaves; ++i) {
        float n = 1.0f - absf(gradientNoise2(x, y, seed + static_cast<uint32_t>(i) * 733u));
        n *= n;
        n *= weight;
        weight = saturate(n * 2.0f);
        sum += n * amp;
        norm += amp;
        amp *= gain;
        x = x * lacunarity + 31.7f;
        y = y * lacunarity + 5.3f;
    }
    return norm > 0.0f ? sum / norm : 0.0f;
}

float worley2(float x, float y, uint32_t seed, int period) {
    int ix = floorI(x), iy = floorI(y);
    float best = 1e9f;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            int cx = ix + dx, cy = iy + dy;
            uint32_t h = hash2(wrapI(cx, period), wrapI(cy, period), seed);
            float px = static_cast<float>(cx) + hashToUnit(h);
            float py = static_cast<float>(cy) + hashToUnit(hashU32(h + 0x9B05688Cu));
            float d = sqr(px - x) + sqr(py - y);
            if (d < best) best = d;
        }
    }
    return std::sqrt(best);
}

float worley3(float x, float y, float z, uint32_t seed, int period) {
    int ix = floorI(x), iy = floorI(y), iz = floorI(z);
    float best = 1e9f;
    for (int dz = -1; dz <= 1; ++dz) {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                int cx = ix + dx, cy = iy + dy, cz = iz + dz;
                uint32_t h = hash3(wrapI(cx, period), wrapI(cy, period), wrapI(cz, period), seed);
                float px = static_cast<float>(cx) + hashToUnit(h);
                float py = static_cast<float>(cy) + hashToUnit(hashU32(h + 0x9B05688Cu));
                float pz = static_cast<float>(cz) + hashToUnit(hashU32(h + 0x1F83D9ABu));
                float d = sqr(px - x) + sqr(py - y) + sqr(pz - z);
                if (d < best) best = d;
            }
        }
    }
    return std::sqrt(best);
}

} // namespace bw
