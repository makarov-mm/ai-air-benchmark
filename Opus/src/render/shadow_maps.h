// Stabilized cascaded shadow maps. The first cascade follows the player aircraft at close range.
#pragma once

#include <array>
#include <functional>

#include "render/view.h"

namespace bw {

class ShadowMaps {
public:
    using DrawCasters = std::function<void(VkCommandBuffer, const RenderView&)>;

    void Initialize(Gpu& gpu, TextureTable& textures, uint32_t size);
    void Shutdown(Gpu& gpu) { gpu.DestroyImage(map_); }
    /// Positions the cascades for this frame and writes their matrices. `focus` is the player aircraft.
    void Place(FrameData& f, const Vec3d& camera, const Vec3& forward, const Vec3d& focus, bool reset);
    void Render(VkCommandBuffer cmd, const RenderView& base, const DrawCasters& draw);

private:
    struct Cascade {
        Vec3d center;
        float half{}, depth{};
        bool due{};
    };
    std::array<Cascade, kCascades> cascades_{};
    GpuImage map_;
    uint32_t size_{};
    uint32_t frame_{};
    Vec3 right_, up_, forward_;
};

}  // namespace bw
