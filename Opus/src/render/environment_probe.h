// Dynamic reflection cube around the player, refreshed one face per frame and prefiltered for roughness.
#pragma once

#include <functional>

#include "render/view.h"

namespace bw {

class EnvironmentProbe {
public:
    static constexpr uint32_t kMips = 7;             ///< Mips 0-5 hold increasing roughness, mip 6 the diffuse irradiance
    using DrawScene = std::function<void(VkCommandBuffer, const RenderView&)>;

    void Initialize(Gpu& gpu, TextureTable& textures, uint32_t size);
    void Shutdown(Gpu& gpu);
    /// Draws and filters one face. `base` supplies time, sun and textures.
    void Update(Gpu& gpu, VkCommandBuffer cmd, const FrameData& base, const Vec3d& center, uint32_t face, const DrawScene& draw);
    /// Filters every face again, used after all of them were redrawn at once.
    void FilterAll(Gpu& gpu, VkCommandBuffer cmd);
    uint32_t NextFace() { return face_ = (face_ + 1) % 6; }

private:
    void Filter(Gpu& gpu, VkCommandBuffer cmd, uint32_t face);

    GpuImage color_, depth_, raw_, filtered_;
    VkPipeline resolve_{}, filter_{};
    uint32_t face_{};
    uint32_t size_{};
};

/// Fills the view dependent part of the frame constants.
void SetFrameView(FrameData& f, const Vec3d& camera, const Vec3& right, const Vec3& up, const Vec3& forward, float tanHalfWidth, float tanHalfHeight, float nearPlane,
                  uint32_t width, uint32_t height);

}  // namespace bw
