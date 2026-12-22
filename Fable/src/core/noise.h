// BREAKWATER - deterministic random numbers and procedural noise (original implementation).
#pragma once

#include "core/math.h"

namespace bw {

// The single seed every deterministic procedural system derives from.
constexpr uint32_t kWorldSeed = 19440817u;

// Small deterministic generator: 64-bit linear congruential state with an output mixing step.
struct Rng {
    uint64_t state = 0x1234567890ABCDEFull;
    Rng() = default;
    explicit Rng(uint64_t seed) { reseed(seed); }
    // Multipliers and increments are fractional parts of square roots of small primes (forced odd).
    void reseed(uint64_t seed) {
        state = seed * 0x6A09E667F3BCC909ull + 0xBB67AE8584CAA73Bull;
        nextU32();
        nextU32();
    }
    uint32_t nextU32() {
        state = state * 0x3C6EF372FE94F82Dull + 0xA54FF53A5F1D36F1ull;
        uint64_t x = state;
        x ^= x >> 31;
        x *= 0x510E527FADE682D1ull;
        x ^= x >> 29;
        return static_cast<uint32_t>(x >> 32);
    }
    // Uniform in [0, 1).
    float next01() { return static_cast<float>(nextU32() >> 8) * (1.0f / 16777216.0f); }
    float range(float a, float b) { return a + (b - a) * next01(); }
    int rangeInt(int a, int bInclusive) {
        uint32_t span = static_cast<uint32_t>(bInclusive - a + 1);
        return a + static_cast<int>(nextU32() % (span ? span : 1u));
    }
    float signedUnit() { return next01() * 2.0f - 1.0f; }
    // Approximately normal distributed value (sum of uniforms), mean 0, sigma about 1.
    float gaussian() {
        float s = next01() + next01() + next01() + next01() + next01() + next01();
        return (s - 3.0f) * 1.41421356f;
    }
    Vec3 unitVector() {
        float z = signedUnit();
        float a = next01() * kTwoPi;
        float r = std::sqrt(maxf(0.0f, 1.0f - z * z));
        return {r * std::cos(a), z, r * std::sin(a)};
    }
    Vec3 inUnitSphere() { return unitVector() * std::cbrt(next01()); }
};

// Integer lattice hashes.
uint32_t hashU32(uint32_t x);
uint32_t hash2(int x, int y, uint32_t seed);
uint32_t hash3(int x, int y, int z, uint32_t seed);
inline float hashToUnit(uint32_t h) { return static_cast<float>(h >> 8) * (1.0f / 16777216.0f); }

// Gradient noise in [-1, 1]. 'period' > 0 makes the lattice wrap (tileable); 0 disables wrapping.
float gradientNoise2(float x, float y, uint32_t seed, int period = 0);
float gradientNoise3(float x, float y, float z, uint32_t seed, int period = 0);
// Fractal sums. Result roughly in [-1, 1].
float fbm2(float x, float y, int octaves, float lacunarity, float gain, uint32_t seed);
float fbm3(float x, float y, float z, int octaves, float lacunarity, float gain, uint32_t seed, int period = 0);
// Ridged multifractal in [0, 1].
float ridged2(float x, float y, int octaves, float lacunarity, float gain, uint32_t seed);
// Cellular (Worley) noise: distance to the nearest feature point, in cell units (0 .. ~1).
float worley2(float x, float y, uint32_t seed, int period = 0);
float worley3(float x, float y, float z, uint32_t seed, int period = 0);

} // namespace bw
