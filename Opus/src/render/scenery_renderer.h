// Buildings, vehicles, vessels, stone walls and fences.
#pragma once

#include <vector>

#include "render/scenery_mesh.h"
#include "render/view.h"

namespace bw {

class SceneryRenderer {
public:
    void Initialize(Gpu& gpu, const Scenery& scenery, TextureTable& textures, VkSampleCountFlagBits samples, uint32_t textureSize);
    void Shutdown(Gpu& gpu);
    void Draw(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view);
    void DrawShadow(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view) const;

private:
    struct WallInstance { Vec3 a, b; uint32_t kind; };

    GpuBuffer vertices_, indices_;
    std::vector<SceneryBatch> batches_;
    std::vector<WallInstance> walls_, nearWalls_, farWalls_;
    GpuImage albedo_, normal_;
    VkPipeline main_{}, environment_{}, depth_{}, wall_{};
};

}  // namespace bw
