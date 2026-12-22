// Sky tables, sunlight at ground level and the sky pass.
#pragma once

#include "render/view.h"

namespace bw {

class Atmosphere {
public:
    static constexpr float kSunIntensity = 22.0f;       ///< Irradiance above the atmosphere in scene units
    static constexpr float kSunAngularRadius = 0.0062f;

    void Initialize(Gpu& gpu, TextureTable& textures, VkSampleCountFlagBits samples);
    void Shutdown(Gpu& gpu);
    /// Refreshes the sky table for the current camera altitude.
    void Update(Gpu& gpu, VkCommandBuffer cmd, VkDeviceAddress frame);
    void Draw(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view);
    /// Direct sunlight that reaches sea level for the fixed sun elevation.
    static Vec3 SunColor();

private:
    GpuImage transmittance_, multiScatter_, skyView_;
    VkPipeline skyViewPipeline_{}, main_{}, environment_{};
};

}  // namespace bw
