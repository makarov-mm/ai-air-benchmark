// Draws the two-dimensional canvas over the finished image.
#pragma once

#include "render/gpu.h"
#include "ui/canvas.h"

namespace bw {

class HudRenderer {
public:
    void Initialize(Gpu& gpu, const Font& font, VkFormat format);
    void Shutdown(Gpu& gpu);
    /// Records into the active output pass.
    void Draw(Gpu& gpu, VkCommandBuffer cmd, const Canvas& canvas) const;

private:
    GpuImage atlas_;
    VkPipeline pipeline_{};
};

}  // namespace bw
