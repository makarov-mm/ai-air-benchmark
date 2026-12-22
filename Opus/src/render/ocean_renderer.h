// Spectral ocean: three cascades of a wave simulation drawn on nested grids around the camera.
#pragma once

#include "render/view.h"

namespace bw {

class OceanRenderer {
public:
    void Initialize(Gpu& gpu, TextureTable& textures, VkSampleCountFlagBits samples);
    void Shutdown(Gpu& gpu);
    /// Advances the wave simulation and refreshes the displacement and slope maps.
    void Simulate(Gpu& gpu, VkCommandBuffer cmd, double time, double deltaTime);
    void Draw(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view);

private:
    static constexpr uint32_t kSize = 256;
    static constexpr uint32_t kCascadeCount = 3;
    static constexpr uint32_t kFields = 4;
    static constexpr int kGrid = 128;
    static constexpr int kRings = 12;

    GpuBuffer spectrum_, fields_, scratch_, indices_, innerIndices_;
    uint32_t indexCount_{}, innerIndexCount_{};
    GpuImage displacement_, slope_;
    VkPipeline spectrumPipeline_{}, update_{}, fft_{}, assemble_{}, main_{}, environment_{};
    bool ready_{};
};

}  // namespace bw
