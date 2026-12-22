#include "core/Noise.h"

namespace bw::noise {

static inline uint32_t MixHash(uint32_t h) {
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}

uint32_t Hash2D(int x, int y, uint32_t seed) {
    uint32_t h = seed;
    h ^= static_cast<uint32_t>(x) * 0x27d4eb2du;
    h = MixHash(h);
    h ^= static_cast<uint32_t>(y) * 0x165667b1u;
    return MixHash(h);
}

uint32_t Hash3D(int x, int y, int z, uint32_t seed) {
    uint32_t h = seed;
    h ^= static_cast<uint32_t>(x) * 0x27d4eb2du;
    h ^= static_cast<uint32_t>(y) * 0x165667b1u;
    h ^= static_cast<uint32_t>(z) * 0x9e3779b9u;
    return MixHash(h);
}

static inline float HashToSignedFloat(uint32_t h) {
    return (static_cast<float>(h >> 8u) * (1.0f / 8388608.0f)) - 1.0f;
}

static inline float Quintic(float t) {
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

float Value2D(float x, float y, uint32_t seed) {
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    float fx = Quintic(x - static_cast<float>(ix));
    float fy = Quintic(y - static_cast<float>(iy));

    float v00 = HashToSignedFloat(Hash2D(ix, iy, seed));
    float v10 = HashToSignedFloat(Hash2D(ix + 1, iy, seed));
    float v01 = HashToSignedFloat(Hash2D(ix, iy + 1, seed));
    float v11 = HashToSignedFloat(Hash2D(ix + 1, iy + 1, seed));

    return Lerp(Lerp(v00, v10, fx), Lerp(v01, v11, fx), fy);
}

float Value3D(float x, float y, float z, uint32_t seed) {
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    int iz = static_cast<int>(std::floor(z));
    float fx = Quintic(x - static_cast<float>(ix));
    float fy = Quintic(y - static_cast<float>(iy));
    float fz = Quintic(z - static_cast<float>(iz));

    auto sample = [&](int dx, int dy, int dz) {
        return HashToSignedFloat(Hash3D(ix + dx, iy + dy, iz + dz, seed));
    };

    float c00 = Lerp(sample(0, 0, 0), sample(1, 0, 0), fx);
    float c10 = Lerp(sample(0, 1, 0), sample(1, 1, 0), fx);
    float c01 = Lerp(sample(0, 0, 1), sample(1, 0, 1), fx);
    float c11 = Lerp(sample(0, 1, 1), sample(1, 1, 1), fx);
    return Lerp(Lerp(c00, c10, fy), Lerp(c01, c11, fy), fz);
}

static inline float GradDot2D(uint32_t hash, float dx, float dy) {
    switch (hash & 7u) {
        case 0: return  dx + dy;
        case 1: return -dx + dy;
        case 2: return  dx - dy;
        case 3: return -dx - dy;
        case 4: return  dx * 1.41421356f;
        case 5: return -dx * 1.41421356f;
        case 6: return  dy * 1.41421356f;
        default: return -dy * 1.41421356f;
    }
}

float Gradient2D(float x, float y, uint32_t seed) {
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    float tx = x - static_cast<float>(ix);
    float ty = y - static_cast<float>(iy);
    float u = Quintic(tx);
    float v = Quintic(ty);

    float n00 = GradDot2D(Hash2D(ix, iy, seed), tx, ty);
    float n10 = GradDot2D(Hash2D(ix + 1, iy, seed), tx - 1.0f, ty);
    float n01 = GradDot2D(Hash2D(ix, iy + 1, seed), tx, ty - 1.0f);
    float n11 = GradDot2D(Hash2D(ix + 1, iy + 1, seed), tx - 1.0f, ty - 1.0f);

    return Clamp(Lerp(Lerp(n00, n10, u), Lerp(n01, n11, u), v) * 0.7071f, -1.0f, 1.0f);
}

static inline float GradDot3D(uint32_t hash, float x, float y, float z) {
    uint32_t h = hash & 15u;
    float u = h < 8u ? x : y;
    float v = h < 4u ? y : (h == 12u || h == 14u ? x : z);
    return ((h & 1u) ? -u : u) + ((h & 2u) ? -v : v);
}

float Gradient3D(float x, float y, float z, uint32_t seed) {
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    int iz = static_cast<int>(std::floor(z));
    float tx = x - static_cast<float>(ix);
    float ty = y - static_cast<float>(iy);
    float tz = z - static_cast<float>(iz);
    float u = Quintic(tx);
    float v = Quintic(ty);
    float w = Quintic(tz);

    auto g = [&](int dx, int dy, int dz) {
        return GradDot3D(Hash3D(ix + dx, iy + dy, iz + dz, seed),
                         tx - static_cast<float>(dx),
                         ty - static_cast<float>(dy),
                         tz - static_cast<float>(dz));
    };

    float x00 = Lerp(g(0, 0, 0), g(1, 0, 0), u);
    float x10 = Lerp(g(0, 1, 0), g(1, 1, 0), u);
    float x01 = Lerp(g(0, 0, 1), g(1, 0, 1), u);
    float x11 = Lerp(g(0, 1, 1), g(1, 1, 1), u);
    return Clamp(Lerp(Lerp(x00, x10, v), Lerp(x01, x11, v), w), -1.0f, 1.0f);
}

float Worley3D(float x, float y, float z, uint32_t seed) {
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    int iz = static_cast<int>(std::floor(z));
    float minDistSq = 10.0f;

    for (int dz = -1; dz <= 1; ++dz) {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                uint32_t h1 = Hash3D(ix + dx, iy + dy, iz + dz, seed);
                uint32_t h2 = MixHash(h1 ^ 0x5bf03635u);
                uint32_t h3 = MixHash(h2 ^ 0x1b873593u);
                float px = static_cast<float>(ix + dx) + (static_cast<float>(h1 & 0xFFFFu) / 65535.0f);
                float py = static_cast<float>(iy + dy) + (static_cast<float>(h2 & 0xFFFFu) / 65535.0f);
                float pz = static_cast<float>(iz + dz) + (static_cast<float>(h3 & 0xFFFFu) / 65535.0f);
                float ox = px - x;
                float oy = py - y;
                float oz = pz - z;
                float d2 = ox * ox + oy * oy + oz * oz;
                if (d2 < minDistSq) minDistSq = d2;
            }
        }
    }
    return Saturate(1.0f - std::sqrt(minDistSq));
}

float Fbm2D(float x, float y, int octaves, float lacunarity, float gain, uint32_t seed) {
    float sum = 0.0f;
    float amp = 0.5f;
    float norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * Gradient2D(x, y, seed + static_cast<uint32_t>(i * 1013));
        norm += amp;
        x *= lacunarity;
        y *= lacunarity;
        amp *= gain;
    }
    return norm > 0.0f ? (sum / norm) : 0.0f;
}

float RidgedFbm2D(float x, float y, int octaves, float lacunarity, float gain, uint32_t seed) {
    float sum = 0.0f;
    float amp = 0.5f;
    float weight = 1.0f;
    float norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        float n = 1.0f - std::fabs(Gradient2D(x, y, seed + static_cast<uint32_t>(i * 2713)));
        n = n * n * weight;
        weight = Saturate(n * 1.8f);
        sum += n * amp;
        norm += amp;
        x *= lacunarity;
        y *= lacunarity;
        amp *= gain;
    }
    return norm > 0.0f ? (sum / norm) : 0.0f;
}

float Fbm3D(float x, float y, float z, int octaves, float lacunarity, float gain, uint32_t seed) {
    float sum = 0.0f;
    float amp = 0.5f;
    float norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * Gradient3D(x, y, z, seed + static_cast<uint32_t>(i * 1619));
        norm += amp;
        x *= lacunarity;
        y *= lacunarity;
        z *= lacunarity;
        amp *= gain;
    }
    return norm > 0.0f ? (sum / norm) : 0.0f;
}

} // namespace bw::noise
