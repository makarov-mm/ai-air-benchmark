// Volumetric cumulus: noise volumes, precomputed sunlight, half-resolution integration and temporal filtering.
#pragma once

#include <array>

#include "render/view.h"

namespace bw {

class CloudField;

class CloudRenderer {
public:
    void Initialize(Gpu& gpu, const CloudField& field, TextureTable& textures, VkSampleCountFlagBits samples, uint32_t lightSize, uint32_t shadowSize);
    void Shutdown(Gpu& gpu);
    void Resize(Gpu& gpu, uint32_t width, uint32_t height);
    /// Integrates sunlight through the whole layer and its shadow on the ground. The sun never moves, so this runs once.
    void BakeLight(Gpu& gpu, VkCommandBuffer cmd, VkDeviceAddress frame);
    /// Computes the cloud image for the current view. `depth` is the resolved scene depth.
    void March(Gpu& gpu, VkCommandBuffer cmd, VkDeviceAddress frame, uint32_t depth);
    /// Blends the clouds over the multisampled scene inside an active color pass.
    void Composite(Gpu& gpu, VkCommandBuffer cmd, VkDeviceAddress frame, uint32_t sceneDepth) const;
    /// Filtered cloud color with transmittance in the alpha channel.
    uint32_t Result() const { return history_[current_].sampled; }

private:
    GpuImage field_, skip_, light_, shadow_, noise_, detail_;
    GpuImage color_, guide_;
    std::array<GpuImage, 2> history_, historyGuide_;
    size_t current_{};
    VkSampleCountFlagBits samples_{VK_SAMPLE_COUNT_1_BIT};
    VkPipeline lightPipeline_{}, shadowPipeline_{}, march_{}, temporal_{}, composite_{};
};

}  // namespace bw
