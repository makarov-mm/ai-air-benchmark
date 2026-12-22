// BREAKWATER - procedural texture generation (CPU): tiling noise, volumetric cloud noise and the
// particle sprite atlas. Everything is derived from the world seed.
#pragma once

#include <cstdint>
#include <vector>

namespace bw {

constexpr int kNoiseTexSize = 512;
constexpr int kCloudNoiseSize = 96;
constexpr int kCloudDetailSize = 32;
constexpr int kParticleAtlasSize = 512;
constexpr int kParticleCells = 4; // cells per side

// RGBA8 tiling noise: R = low frequency fractal, G = second fractal, B = cellular, A = fine fractal.
void generateNoiseTexture(std::vector<uint8_t>& rgba);
// RG8 volume: R = billowy base shape, G = cellular erosion pattern. Tiles in all directions.
void generateCloudNoise(std::vector<uint8_t>& rg);
// R8 volume: high frequency cellular detail. Tiles in all directions.
void generateCloudDetail(std::vector<uint8_t>& r);
// RGBA8 sprite atlas: RG = surface slope for lighting, B = thickness, A = opacity.
void generateParticleAtlas(std::vector<uint8_t>& rgba);

enum ParticleCell : int {
    CellSmoke0 = 0, CellSmoke1, CellSmoke2, CellSmoke3, CellFlame0, CellFlame1, CellGlow, CellSpray,
    CellFoam, CellDust, CellShard0, CellShard1, CellCasing, CellRing, CellFireball, CellStar
};

} // namespace bw
