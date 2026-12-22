// Quadtree terrain with morphing level of detail and shared ground textures.
#pragma once

#include <vector>

#include "render/view.h"

namespace bw {

class Terrain;

class TerrainRenderer {
public:
    void Initialize(Gpu& gpu, const Terrain& terrain, TextureTable& textures, VkSampleCountFlagBits samples, uint32_t textureSize);
    void Shutdown(Gpu& gpu);
    void Draw(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view);

private:
    static constexpr int kGrid = 64;
    static constexpr int kLevels = 9;                 ///< Leaf patches of 384 m up to the whole region
    static constexpr double kLeaf = 384.0;
    // Detailed road map around both main islands, identical constants in shaders/terrain_common.glsl
    static constexpr int kRoadWidth = 1792, kRoadHeight = 4928;
    static constexpr float kRoadTexel = 2.0f, kRoadEast = -2250.0f, kRoadSouth = -2100.0f;
    struct Bounds { float lo, hi; };
    struct Patch { Vec2 origin; float size, range; };

    GpuImage BuildRoadMap(Gpu& gpu) const;
    void Select(const RenderView& view, int level, int x, int z, std::vector<Patch>& out) const;
    double RangeOf(int level, float detail) const { return 860.0 * detail * static_cast<double>(1 << level); }

    std::vector<std::vector<Bounds>> bounds_;         ///< Elevation range per node and level
    std::vector<Patch> patches_;
    GpuImage heightFine_, heightCoarse_, normalFine_, normalCoarse_, surfaceFine_, surfaceCoarse_, shadow_, shore_, albedo_, normal_, roads_;
    GpuBuffer indices_;
    uint32_t indexCount_{};
    VkPipeline main_{}, environment_{};
};

/// Runs shaders/materials.comp for a set of layers and returns color and normal arrays with mipmaps.
void GenerateMaterialArrays(Gpu& gpu, uint32_t set, uint32_t layers, uint32_t size, GpuImage& albedo, GpuImage& normal);

uint32_t MipCount(uint32_t size);

}  // namespace bw
