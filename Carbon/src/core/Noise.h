#pragma once

#include <cstdint>
#include "core/Math.h"

namespace bw {

// Deterministic procedural 2D & 3D noise functions seeded from 19440817.
namespace noise {

uint32_t Hash2D(int x, int y, uint32_t seed = kFixedWorldSeed);
uint32_t Hash3D(int x, int y, int z, uint32_t seed = kFixedWorldSeed);

// Smooth value noise in [-1, 1]
float Value2D(float x, float y, uint32_t seed = kFixedWorldSeed);
float Value3D(float x, float y, float z, uint32_t seed = kFixedWorldSeed);

// Smooth gradient Perlin-style noise in [-1, 1]
float Gradient2D(float x, float y, uint32_t seed = kFixedWorldSeed);
float Gradient3D(float x, float y, float z, uint32_t seed = kFixedWorldSeed);

// Inverted Worley cellular noise in [0, 1] for cumulus cloud billows
float Worley3D(float x, float y, float z, uint32_t seed = kFixedWorldSeed);

// Fractal Brownian Motion in roughly [-1, 1]
float Fbm2D(float x, float y, int octaves = 4, float lacunarity = 2.03f, float gain = 0.5f, uint32_t seed = kFixedWorldSeed);
float RidgedFbm2D(float x, float y, int octaves = 4, float lacunarity = 2.07f, float gain = 0.5f, uint32_t seed = kFixedWorldSeed);
float Fbm3D(float x, float y, float z, int octaves = 4, float lacunarity = 2.03f, float gain = 0.5f, uint32_t seed = kFixedWorldSeed);

} // namespace noise
} // namespace bw
