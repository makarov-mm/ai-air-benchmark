// Coherent noise used by the terrain, scenery and cloud generators.
#pragma once

#include "core/math.h"
#include "core/random.h"

namespace bw {

struct NoiseSample {
    float value{};
    Vec2 gradient{};
};

/// Two-dimensional gradient noise in about [-1, 1] with analytic derivatives.
NoiseSample GradientNoiseD(Vec2 p, uint32_t seed);
float GradientNoise(Vec2 p, uint32_t seed);
/// Three-dimensional gradient noise in about [-1, 1].
float GradientNoise3(Vec3 p, uint32_t seed);

/// Fractal sum of gradient noise, normalized to about [-1, 1].
float Fbm(Vec2 p, int octaves, uint32_t seed, float gain = 0.5f, float lacunarity = 2.03f);
/// Fractal ridges in [0, 1]. One marks a crest.
float RidgedFbm(Vec2 p, int octaves, uint32_t seed, float gain = 0.5f, float lacunarity = 2.07f);
/// Fractal sum damped on steep slopes, which carves valleys that resemble erosion. Range about [-1, 1].
float ErodedFbm(Vec2 p, int octaves, uint32_t seed, float strength = 1.0f);

struct CellSample {
    float nearest{};   ///< Distance to the closest feature point.
    float second{};    ///< Distance to the second closest feature point.
    uint32_t id{};     ///< Hash of the owning cell.
};
CellSample CellNoise(Vec2 p, uint32_t seed);

}  // namespace bw
