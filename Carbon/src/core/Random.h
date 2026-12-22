#pragma once

#include <cstdint>
#include "core/Math.h"

namespace bw {

// Deterministic PCG32 pseudo-random generator seeded with fixed project seed 19440817.
class Rng {
public:
    explicit constexpr Rng(uint64_t seed = kFixedWorldSeed, uint64_t stream = 54u) {
        Seed(seed, stream);
    }

    constexpr void Seed(uint64_t seed, uint64_t stream = 54u) {
        m_state = 0u;
        m_inc = (stream << 1u) | 1u;
        NextU32();
        m_state += seed;
        NextU32();
    }

    constexpr uint32_t NextU32() {
        uint64_t oldState = m_state;
        m_state = oldState * 6364136223846793005ULL + m_inc;
        uint32_t xorshifted = static_cast<uint32_t>(((oldState >> 18u) ^ oldState) >> 27u);
        uint32_t rot = static_cast<uint32_t>(oldState >> 59u);
        return (xorshifted >> rot) | (xorshifted << ((0u - rot) & 31u));
    }

    // [0, 1)
    float NextFloat01() {
        return static_cast<float>(NextU32() >> 8u) * (1.0f / 16777216.0f);
    }

    // [minVal, maxVal)
    float Range(float minVal, float maxVal) {
        return minVal + (maxVal - minVal) * NextFloat01();
    }

    // [-1, 1)
    float Signed() {
        return Range(-1.0f, 1.0f);
    }

    Vec3 UnitVector() {
        float z = Signed();
        float a = Range(0.0f, kTwoPi);
        float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
        return {r * std::cos(a), z, r * std::sin(a)};
    }

private:
    uint64_t m_state = 0u;
    uint64_t m_inc = 109u;
};

} // namespace bw
