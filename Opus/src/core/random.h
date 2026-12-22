// Deterministic pseudo random numbers. Every generator in the project derives from kWorldSeed.
#pragma once

#include <cstdint>

#include "core/math.h"

namespace bw {

inline constexpr uint32_t kWorldSeed = 19440817u;

/// Integer hash with good avalanche behavior.
constexpr uint32_t Hash(uint32_t v) {
    v ^= v >> 16;
    v *= 0x7feb352du;
    v ^= v >> 15;
    v *= 0x846ca68bu;
    v ^= v >> 16;
    return v;
}
constexpr uint32_t Hash(uint32_t a, uint32_t b) { return Hash(a ^ (Hash(b) + 0x9e3779b9u + (a << 6) + (a >> 2))); }
constexpr uint32_t Hash(uint32_t a, uint32_t b, uint32_t c) { return Hash(Hash(a, b), c); }
/// Maps a hash to [0, 1).
constexpr float HashToUnit(uint32_t h) { return static_cast<float>(h >> 8) * (1.0f / 16777216.0f); }

/// Small permuted congruential generator. Identical sequences on every platform.
class Random {
public:
    explicit constexpr Random(uint32_t seed = kWorldSeed, uint32_t stream = 1) { Seed(seed, stream); }
    constexpr void Seed(uint32_t seed, uint32_t stream = 1) {
        state_ = 0;
        increment_ = (static_cast<uint64_t>(stream) << 1) | 1u;
        Next();
        state_ += seed;
        Next();
    }
    constexpr uint32_t Next() {
        const uint64_t old = state_;
        state_ = old * 6364136223846793005ull + increment_;
        const uint32_t shifted = static_cast<uint32_t>(((old >> 18) ^ old) >> 27);
        const uint32_t rotation = static_cast<uint32_t>(old >> 59);
        return (shifted >> rotation) | (shifted << ((32u - rotation) & 31u));
    }
    /// Uniform value in [0, 1).
    constexpr float Unit() { return HashToUnit(Next()); }
    constexpr float Range(float lo, float hi) { return lo + (hi - lo) * Unit(); }
    constexpr double Range(double lo, double hi) { return lo + (hi - lo) * static_cast<double>(Unit()); }
    constexpr int Int(int lo, int hiInclusive) {
        return lo + static_cast<int>(Next() % static_cast<uint32_t>(hiInclusive - lo + 1));
    }
    constexpr bool Chance(float probability) { return Unit() < probability; }
    /// Approximately normal distribution with unit deviation, bounded to three deviations.
    float Gaussian() {
        float sum = 0.0f;
        for (int i = 0; i < 6; ++i) sum += Unit();
        return Clamp((sum - 3.0f) * 1.41421356f, -3.0f, 3.0f);
    }
    /// Uniformly distributed unit vector.
    Vec3 Direction() {
        const float z = Range(-1.0f, 1.0f), a = Range(0.0f, 2.0f * kPiF);
        const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
        return {r * std::cos(a), z, r * std::sin(a)};
    }

private:
    uint64_t state_{};
    uint64_t increment_{1};
};

}  // namespace bw
