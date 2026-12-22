#pragma once

#include "../core/Math.h"
#include "../core/Aircraft.h"
#include <vector>
#include <cstdint>

namespace bw {

struct Texture2DData {
    int width = 0;
    int height = 0;
    bool srgb = false;
    std::vector<uint8_t> rgba; // RGBA8
};

struct Texture3DData {
    int width = 0;
    int height = 0;
    int depth = 0;
    std::vector<uint8_t> rgba; // RGBA8
};

struct MaterialTextureSet {
    Texture2DData albedo; // sRGB RGBA8
    Texture2DData normal; // Linear tangent-space normal RGBA8
    Texture2DData orm;    // Linear: R=AO, G=Roughness, B=Metallic, A=Extra/EmissiveMask
};

// Procedural PBR aircraft livery textures (with markings, panel seams, rivets, wear & exhaust soot!)
MaterialTextureSet GenerateAircraftTextures(AircraftType type, uint64_t seed = kDefaultSeed);

// Procedural runway asphalt texture (1600m x 44m strip with dark tire skid streaks, '36' & '18' numbers, lines!)
MaterialTextureSet GenerateRunwayTextures(uint64_t seed = kDefaultSeed);

// Procedural tiled detail material for terrain & scenery props (concrete/metal/brick/bark normal+roughness)
MaterialTextureSet GenerateWorldDetailTextures(uint64_t seed = kDefaultSeed);

// Soft multi-lobe volumetric smoke / fire / spray puff billboard sprite sheet (4x4 variants)
Texture2DData GenerateParticleAtlas(uint64_t seed = kDefaultSeed);

// Tileable 3D Perlin-Worley noise volume (64^3) for volumetric 3D cumulus cloud rendering
Texture3DData GenerateCloudNoiseVolume3D(uint64_t seed = kDefaultSeed);

} // namespace bw
