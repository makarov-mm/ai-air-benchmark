// Forests with detailed trees near the camera, captured pictures at distance, and grass beside the runway.
#pragma once

#include <array>
#include <vector>

#include "render/scenery_mesh.h"
#include "render/view.h"

namespace bw {

class Terrain;

class VegetationRenderer {
public:
    void Initialize(Gpu& gpu, const Scenery& scenery, const Terrain& terrain, TextureTable& textures, VkSampleCountFlagBits samples, uint32_t textureSize);
    void Shutdown(Gpu& gpu);
    /// Selects the trees that are drawn with full geometry in this frame.
    void Prepare(Gpu& gpu, const RenderView& view);
    void Draw(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view);
    void DrawShadow(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view);

private:
    static constexpr int kKinds = 3;
    static constexpr float kNearRadius = 165.0f;
    struct Range { uint32_t first{}, count{}; };

    void BuildMeshes(Gpu& gpu);
    void CapturePictures(Gpu& gpu, uint32_t frameSize);
    void DrawPictures(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view, VkPipeline pipeline, float nearRadius, float reach);

    const Scenery* scenery_{};
    const Terrain* terrain_{};
    GpuBuffer trees_, vertices_, indices_;
    std::array<Range, kKinds> meshes_{};
    std::array<Gpu::Upload, kKinds> nearTrees_{};
    std::array<uint32_t, kKinds> nearCounts_{};
    GpuImage foliage_, pictureColor_, pictureNormal_;
    VkPipeline tree_{}, treeDepth_{}, picture_{}, pictureEnvironment_{}, pictureDepth_{}, grass_{};
};

}  // namespace bw
