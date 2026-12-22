#include "render/renderer.h"

#include <cstring>

#include "core/log.h"
#include "world/world.h"

namespace bw {

const char* QualityName(Quality quality) {
    constexpr const char* kNames[] = {"low", "medium", "high"};
    return kNames[static_cast<size_t>(quality)];
}

std::string Renderer::Initialize(HINSTANCE instance, HWND window, const Font& font, const RenderSettings& settings, const RendererPaths& paths) {
    settings_ = settings;
    GpuOptions options;
    options.validation = settings.validation;
    options.vsync = settings.vsync;
    options.preferredDevice = settings.device;
    if (std::string error = gpu_.Initialize(instance, window, paths.shaders, paths.pipelineCache, options); !error.empty()) return error;
    samples_ = gpu_.MaxSamples(static_cast<VkSampleCountFlagBits>(settings.samples));
    hud_.Initialize(gpu_, font, gpu_.Swapchain().format);
    return {};
}

void Renderer::CreateAssets(const World& world, const std::function<void(double)>& progress) {
    const auto scale = [&](uint32_t size) { return std::max(size / static_cast<uint32_t>(std::max(settings_.assetScale, 1)), 16u); };
    constexpr uint32_t kShadowSizes[] = {1024, 1536, 2048};
    constexpr uint32_t kProbeSizes[] = {64, 128, 256};
    const std::function<void()> steps[] = {
        [&] { atmosphere_.Initialize(gpu_, textures_, samples_); },
        [&] { terrain_.Initialize(gpu_, world.terrain, textures_, samples_, scale(1024)); },
        [&] { ocean_.Initialize(gpu_, textures_, samples_); },
        [&] { clouds_.Initialize(gpu_, world.clouds, textures_, samples_, scale(256), scale(2048)); },
        [&] { shadows_.Initialize(gpu_, textures_, scale(kShadowSizes[static_cast<size_t>(settings_.shadows)])); },
        [&] { environment_.Initialize(gpu_, textures_, std::max(scale(kProbeSizes[static_cast<size_t>(settings_.reflections)]), 64u)); },
        [&] { post_.Initialize(gpu_, samples_, gpu_.Swapchain().format); },
        [&] { aircraft_.Initialize(gpu_, samples_, std::max(settings_.assetScale, 1)); },
        [&] { scenery_.Initialize(gpu_, world.scenery, textures_, samples_, scale(1024)); },
        [&] { vegetation_.Initialize(gpu_, world.scenery, world.terrain, textures_, samples_, scale(512)); },
        [&] { particles_.Initialize(gpu_, samples_); },
    };
    for (size_t i = 0; i < std::size(steps); ++i) {
        steps[i]();
        progress(static_cast<double>(i + 1) / static_cast<double>(std::size(steps)));
    }
    assetsReady_ = true;
    Resize();
    LogInfo("Renderer ready: {}x MSAA, shadows {}, clouds {}, reflections {}, {:.0f} MB of device memory", static_cast<int>(samples_), QualityName(settings_.shadows),
            QualityName(settings_.clouds), QualityName(settings_.reflections), static_cast<double>(gpu_.AllocatedBytes()) / 1048576.0);
}

void Renderer::Shutdown() {
    if (gpu_.Device() == VK_NULL_HANDLE) return;
    gpu_.WaitIdle();
    hud_.Shutdown(gpu_);
    if (!assetsReady_) {
        gpu_.Shutdown();
        return;
    }
    gpu_.DestroyImage(color_);
    gpu_.DestroyImage(depth_);
    atmosphere_.Shutdown(gpu_);
    terrain_.Shutdown(gpu_);
    ocean_.Shutdown(gpu_);
    clouds_.Shutdown(gpu_);
    shadows_.Shutdown(gpu_);
    environment_.Shutdown(gpu_);
    post_.Shutdown(gpu_);
    aircraft_.Shutdown(gpu_);
    scenery_.Shutdown(gpu_);
    vegetation_.Shutdown(gpu_);
    particles_.Shutdown(gpu_);
    gpu_.Shutdown();
}

void Renderer::Resize() {
    const uint32_t width = std::max(gpu_.Swapchain().width, 1u), height = std::max(gpu_.Swapchain().height, 1u);
    ImageDesc desc;
    desc.width = width;
    desc.height = height;
    desc.samples = samples_;
    desc.name = "scene color";
    desc.format = kHdrFormat;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    gpu_.RecreateImage(color_, desc);
    desc.name = "scene depth";
    desc.format = kDepthFormat;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    gpu_.RecreateImage(depth_, desc);
    clouds_.Resize(gpu_, width, height);
    post_.Resize(gpu_, width, height);
    historyValid_ = false;
}

void Renderer::FillFrame(FrameData& f, const SceneView& scene) const {
    const uint32_t width = gpu_.Swapchain().width, height = gpu_.Swapchain().height;
    const float tanHeight = std::tan(scene.camera.verticalFov * 0.5f), tanWidth = tanHeight * static_cast<float>(width) / static_cast<float>(height);
    const Quat q = scene.camera.orientation;
    SetFrameView(f, scene.camera.position, q.Right(), q.Up(), q.Forward(), tanWidth, tanHeight, scene.camera.nearPlane, width, height);
    f.previousViewProjection = historyValid_ ? previousViewProjection_ : f.viewProjection;
    f.previousCamera = Vec3(historyValid_ ? previousCamera_ : scene.camera.position);
    f.time = static_cast<float>(std::fmod(scene.time, 4096.0));
    f.deltaTime = static_cast<float>(scene.deltaTime);
    f.sunDirection = Vec3(geo::SunDirection());
    f.sunAngularRadius = Atmosphere::kSunAngularRadius;
    f.sunColor = Atmosphere::SunColor();
    f.sunIntensity = Atmosphere::kSunIntensity;
    f.wind = Vec3(geo::kWind);
    f.cloudTime = static_cast<float>(scene.time);
    f.frameIndex = frameIndex_;
    f.cloudQuality = static_cast<uint32_t>(settings_.clouds);
    f.shadowQuality = static_cast<uint32_t>(settings_.shadows);
    f.historyValid = historyValid_ && !scene.camera.cut ? 1u : 0u;
    f.simple = 0;
    f.propWash = Vec3(scene.focus);
    f.propWashStrength = scene.propWash;
    std::copy(scene.wheels.begin(), scene.wheels.end(), f.wheels);
    f.textures = textures_;
    const auto copy = [](const auto& source, auto* target, uint32_t& count, size_t limit) {
        count = static_cast<uint32_t>(std::min(source.size(), limit));
        std::copy_n(source.begin(), count, target);
    };
    copy(scene.lights, f.lights, f.lightCount, kMaxLights);
    copy(scene.foam, f.foam, f.foamCount, kMaxFoam);
    copy(scene.scorch, f.scorch, f.scorchCount, kMaxScorch);
}

void Renderer::DrawOpaque(VkCommandBuffer cmd, const RenderView& view) {
    if (!view.environment) {
        aircraft_.DrawOpaque(gpu_, cmd, view);
        particles_.DrawChunks(gpu_, cmd, view);
    }
    scenery_.Draw(gpu_, cmd, view);
    vegetation_.Draw(gpu_, cmd, view);
    terrain_.Draw(gpu_, cmd, view);
    ocean_.Draw(gpu_, cmd, view);
    atmosphere_.Draw(gpu_, cmd, view);
}

void Renderer::DrawTransparent(VkCommandBuffer cmd, const RenderView& view) {
    // Particles are interleaved with glazing and propeller disks from far to near.
    for (const AircraftRenderer::Translucent& item : aircraft_.Translucents()) {
        particles_.DrawBeyond(gpu_, cmd, view, item.distance, post_.Depth().sampled);
        aircraft_.DrawTranslucent(gpu_, cmd, view, item);
    }
    particles_.DrawBeyond(gpu_, cmd, view, -1.0f, post_.Depth().sampled);
}

bool Renderer::RenderPlain(const Canvas& canvas) {
    Gpu::Frame frame;
    if (!gpu_.BeginFrame(frame)) return false;
    BeginPass(frame.cmd, {frame.targetView, VK_ATTACHMENT_LOAD_OP_CLEAR, {}, {}, gpu_.Swapchain().width, gpu_.Swapchain().height});
    hud_.Draw(gpu_, frame.cmd, canvas);
    EndPass(frame.cmd);
    gpu_.EndFrame(frame);
    return true;
}

bool Renderer::Render(const SceneView& scene, const Canvas* overlay) {
    Gpu::Frame frame;
    if (!gpu_.BeginFrame(frame)) return false;
    if (gpu_.ConsumeResized()) Resize();
    if (scene.camera.cut) historyValid_ = false;
    const uint32_t width = color_.desc.width, height = color_.desc.height;
    const VkCommandBuffer cmd = frame.cmd;
    statistics_ = {};

    const Gpu::Upload upload = gpu_.Allocate(sizeof(FrameData));
    auto& f = *static_cast<FrameData*>(upload.data);
    f = {};
    FillFrame(f, scene);
    shadows_.Place(f, scene.camera.position, f.cameraForward, scene.focus, scene.rebuildEnvironment || frameIndex_ == 0);

    RenderView view;
    view.frame = upload.address;
    view.data = &f;
    view.camera = scene.camera.position;
    view.frustum = Frustum::Perspective(f.cameraRight, f.cameraUp, f.cameraForward, f.tanHalfWidth, f.tanHalfHeight);
    view.statistics = &statistics_;

    aircraft_.Prepare(gpu_, scene, static_cast<float>(height) / (2.0f * f.tanHalfHeight));
    vegetation_.Prepare(gpu_, view);
    particles_.Prepare(gpu_, scene);

    constexpr VkPipelineStageFlags2 kDepthStages = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    constexpr VkAccessFlags2 kDepthAccess = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    constexpr VkAccessFlags2 kColorAccess = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;

    gpu_.BeginTiming(cmd, "Sky and ocean");
    atmosphere_.Update(gpu_, cmd, view.frame);
    ocean_.Simulate(gpu_, cmd, scene.time, scene.deltaTime);
    if (!lightBaked_) {
        clouds_.BakeLight(gpu_, cmd, view.frame);
        lightBaked_ = true;
    }
    gpu_.EndTiming(cmd);

    gpu_.BeginTiming(cmd, "Shadows");
    shadows_.Render(cmd, view, [&](VkCommandBuffer c, const RenderView& v) {
        aircraft_.DrawShadow(gpu_, c, v);
        scenery_.DrawShadow(gpu_, c, v);
        vegetation_.DrawShadow(gpu_, c, v);
    });
    gpu_.EndTiming(cmd);

    gpu_.BeginTiming(cmd, "Reflections");
    const auto drawProbe = [&](VkCommandBuffer c, const RenderView& v) { DrawOpaque(c, v); };
    const Vec3d probe = scene.focus + Vec3d{0, 1.0, 0};
    if (scene.rebuildEnvironment || frameIndex_ == 0) {
        for (uint32_t face = 0; face < 6; ++face) environment_.Update(gpu_, cmd, f, probe, face, drawProbe);
        environment_.FilterAll(gpu_, cmd);
        // The second round picks up light reflected by surfaces that were lit with the first one.
        for (uint32_t face = 0; face < 6; ++face) environment_.Update(gpu_, cmd, f, probe, face, drawProbe);
        environment_.FilterAll(gpu_, cmd);
    } else {
        environment_.Update(gpu_, cmd, f, probe, environment_.NextFace(), drawProbe);
    }
    gpu_.EndTiming(cmd);

    gpu_.BeginTiming(cmd, "Scene");
    Gpu::Transition(cmd, color_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, kColorAccess, true);
    Gpu::Transition(cmd, depth_, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, kDepthStages, kDepthAccess, true);
    BeginPass(cmd, {color_.view, VK_ATTACHMENT_LOAD_OP_DONT_CARE, depth_.view, VK_ATTACHMENT_LOAD_OP_CLEAR, width, height});
    DrawOpaque(cmd, view);
    EndPass(cmd);
    gpu_.EndTiming(cmd);

    gpu_.BeginTiming(cmd, "Clouds");
    post_.ResolveDepth(gpu_, cmd, depth_);
    clouds_.March(gpu_, cmd, view.frame, post_.Depth().sampled);
    Gpu::Transition(cmd, color_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, kColorAccess);
    BeginPass(cmd, {color_.view, VK_ATTACHMENT_LOAD_OP_LOAD, {}, {}, width, height});
    clouds_.Composite(gpu_, cmd, view.frame, depth_.sampled);
    EndPass(cmd);
    gpu_.EndTiming(cmd);

    gpu_.BeginTiming(cmd, "Transparent");
    Gpu::Transition(cmd, depth_, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, kDepthStages, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
    Gpu::Transition(cmd, color_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, kColorAccess);
    BeginPass(cmd, {color_.view, VK_ATTACHMENT_LOAD_OP_LOAD, depth_.view, VK_ATTACHMENT_LOAD_OP_LOAD, width, height});
    DrawTransparent(cmd, view);
    EndPass(cmd);
    gpu_.EndTiming(cmd);

    gpu_.BeginTiming(cmd, "Post");
    post_.ResolveColor(gpu_, cmd, color_);
    post_.Analyze(gpu_, cmd, view.frame, clouds_.Result(), !historyValid_);
    post_.ToneMap(gpu_, cmd, view.frame);
    BeginPass(cmd, {frame.targetView, VK_ATTACHMENT_LOAD_OP_DONT_CARE, {}, {}, width, height});
    post_.Present(gpu_, cmd);
    if (overlay != nullptr) hud_.Draw(gpu_, cmd, *overlay);
    EndPass(cmd);
    gpu_.EndTiming(cmd);

    previousViewProjection_ = f.viewProjection;
    previousCamera_ = scene.camera.position;
    historyValid_ = true;
    ++frameIndex_;
    gpu_.EndFrame(frame);
    return true;
}

}  // namespace bw
