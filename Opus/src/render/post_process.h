// Multisample resolve, bloom, eye adaptation, tone mapping and edge smoothing.
#pragma once

#include "render/view.h"

namespace bw {

class PostProcess {
public:
    void Initialize(Gpu& gpu, VkSampleCountFlagBits samples, VkFormat outputFormat);
    void Shutdown(Gpu& gpu);
    void Resize(Gpu& gpu, uint32_t width, uint32_t height);

    void ResolveDepth(Gpu& gpu, VkCommandBuffer cmd, GpuImage& multisampledDepth);
    void ResolveColor(Gpu& gpu, VkCommandBuffer cmd, GpuImage& multisampledColor);
    /// Computes bloom and exposure. `clouds` holds the transmittance of the cloud layer in its alpha channel.
    void Analyze(Gpu& gpu, VkCommandBuffer cmd, VkDeviceAddress frame, uint32_t clouds, bool reset);
    void ToneMap(Gpu& gpu, VkCommandBuffer cmd, VkDeviceAddress frame);
    /// Final edge smoothing into the currently bound output pass.
    void Present(Gpu& gpu, VkCommandBuffer cmd);

    GpuImage& Hdr() { return hdr_; }
    GpuImage& Depth() { return depth_; }

private:
    static constexpr uint32_t kBloomLevels = 6;
    VkSampleCountFlagBits samples_{VK_SAMPLE_COUNT_1_BIT};
    GpuImage hdr_, depth_, bloom_, display_;
    GpuBuffer exposure_;
    VkPipeline resolve_{}, depthResolve_{}, down_{}, up_{}, exposurePipeline_{}, tonemap_{}, antialias_{};
    uint32_t width_{}, height_{};
};

}  // namespace bw
