// Frame orchestration: owns every pass and records them in order.
#pragma once

#include <functional>
#include <string>

#include "render/aircraft_renderer.h"
#include "render/atmosphere.h"
#include "render/cloud_renderer.h"
#include "render/environment_probe.h"
#include "render/gpu.h"
#include "render/hud_renderer.h"
#include "render/ocean_renderer.h"
#include "render/particle_renderer.h"
#include "render/post_process.h"
#include "render/scene.h"
#include "render/scenery_renderer.h"
#include "render/shadow_maps.h"
#include "render/terrain_renderer.h"
#include "render/vegetation_renderer.h"

namespace bw {

struct World;

enum class Quality : uint32_t { Low, Medium, High };
const char* QualityName(Quality quality);

struct RenderSettings {
    Quality shadows{Quality::High};
    Quality clouds{Quality::High};
    Quality reflections{Quality::High};
    int samples{4};
    bool vsync{true};
    bool validation{};
    int device{-1};
    int assetScale{1};              ///< Divides generated texture sizes, for software rasterizers
};

struct RendererPaths {
    std::string shaders;
    std::string pipelineCache;
};

class Renderer {
public:
    /// Creates the device and the two-dimensional layer. Returns an English error text or an empty string.
    std::string Initialize(HINSTANCE instance, HWND window, const Font& font, const RenderSettings& settings, const RendererPaths& paths);
    /// Builds all assets of the world. The callback receives the finished fraction between the steps.
    void CreateAssets(const World& world, const std::function<void(double)>& progress);
    void Shutdown();
    /// Draws one frame. Returns false when nothing could be shown, for example while minimized.
    bool Render(const SceneView& scene, const Canvas* overlay = nullptr);
    /// Shows only the two-dimensional layer on a plain background.
    bool RenderPlain(const Canvas& canvas);

    Gpu& Device() { return gpu_; }
    const Gpu& Device() const { return gpu_; }
    const SwapchainInfo& Target() const { return gpu_.Swapchain(); }
    const RenderStatistics& Statistics() const { return statistics_; }
    const RenderSettings& Settings() const { return settings_; }
    int Samples() const { return static_cast<int>(samples_); }

private:
    void Resize();
    void FillFrame(FrameData& f, const SceneView& scene) const;
    void DrawOpaque(VkCommandBuffer cmd, const RenderView& view);
    void DrawTransparent(VkCommandBuffer cmd, const RenderView& view);

    Gpu gpu_;
    RenderSettings settings_;
    TextureTable textures_{};
    VkSampleCountFlagBits samples_{VK_SAMPLE_COUNT_4_BIT};
    GpuImage color_, depth_;

    Atmosphere atmosphere_;
    TerrainRenderer terrain_;
    OceanRenderer ocean_;
    CloudRenderer clouds_;
    ShadowMaps shadows_;
    EnvironmentProbe environment_;
    PostProcess post_;
    AircraftRenderer aircraft_;
    SceneryRenderer scenery_;
    VegetationRenderer vegetation_;
    ParticleRenderer particles_;
    HudRenderer hud_;

    RenderStatistics statistics_;
    uint32_t frameIndex_{};
    bool assetsReady_{};
    bool lightBaked_{};
    bool historyValid_{};
    Mat4 previousViewProjection_;
    Vec3d previousCamera_;
    double oceanTime_{-1.0};
};

}  // namespace bw
