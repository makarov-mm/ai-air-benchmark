// Sorted translucent particles and small solid fragments.
#pragma once

#include <vector>

#include "render/scene.h"
#include "render/view.h"

namespace bw {

class ParticleRenderer {
public:
    static constexpr size_t kCapacity = 12288;

    void Initialize(Gpu& gpu, VkSampleCountFlagBits samples);
    void Shutdown(Gpu& gpu);
    /// Sorts the particles from far to near and uploads them.
    void Prepare(Gpu& gpu, const SceneView& scene);
    void DrawChunks(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view) const;
    /// Draws all remaining particles that are farther away than the given distance.
    void DrawBeyond(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view, float distance, uint32_t depth);
    size_t Count() const { return order_.size(); }

private:
    struct Entry { float distance; uint32_t index; };
    std::vector<Entry> order_;
    size_t next_{};
    Gpu::Upload particles_{}, chunks_{};
    uint32_t chunkCount_{};
    VkPipeline particle_{}, chunk_{};
};

}  // namespace bw
