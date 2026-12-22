#include "render/post_process.h"

namespace bw {
namespace {
constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
constexpr VkPipelineStageFlags2 kFragment = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
constexpr VkPipelineStageFlags2 kOutput = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
}  // namespace

void PostProcess::Initialize(Gpu& gpu, VkSampleCountFlagBits samples, VkFormat outputFormat) {
    samples_ = samples;
    GraphicsPipelineDesc desc;
    desc.vertex = "fullscreen.vert";
    desc.cull = VK_CULL_MODE_NONE;
    desc.name = "color resolve";
    desc.fragment = "resolve.frag";
    desc.colors = {kHdrFormat};
    resolve_ = gpu.CreateGraphicsPipeline(desc);
    desc.name = "depth resolve";
    desc.fragment = "depth_resolve.frag";
    desc.colors = {VK_FORMAT_R32_SFLOAT};
    depthResolve_ = gpu.CreateGraphicsPipeline(desc);
    desc.name = "tone mapping";
    desc.fragment = "tonemap.frag";
    desc.colors = {VK_FORMAT_R8G8B8A8_UNORM};
    tonemap_ = gpu.CreateGraphicsPipeline(desc);
    desc.name = "edge smoothing";
    desc.fragment = "antialias.frag";
    desc.colors = {outputFormat};
    antialias_ = gpu.CreateGraphicsPipeline(desc);
    down_ = gpu.CreateComputePipeline("bloom_down.comp");
    up_ = gpu.CreateComputePipeline("bloom_up.comp");
    exposurePipeline_ = gpu.CreateComputePipeline("exposure.comp");
    const std::array<float, 8> initial{0.12f, 1.0f, 0.0f, 0.0f, -10.0f, -10.0f, 0.0f, 0.0f};
    exposure_ = gpu.CreateStaticBuffer("exposure", std::span<const float>(initial), 0);
}

void PostProcess::Shutdown(Gpu& gpu) {
    for (GpuImage* image : {&hdr_, &depth_, &bloom_, &display_}) gpu.DestroyImage(*image);
    gpu.DestroyBuffer(exposure_);
    for (const VkPipeline pipeline : {resolve_, depthResolve_, down_, up_, exposurePipeline_, tonemap_, antialias_}) gpu.DestroyPipeline(pipeline);
}

void PostProcess::Resize(Gpu& gpu, uint32_t width, uint32_t height) {
    width_ = width;
    height_ = height;
    ImageDesc desc;
    desc.width = width;
    desc.height = height;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    desc.name = "resolved color";
    desc.format = kHdrFormat;
    gpu.RecreateImage(hdr_, desc);
    desc.name = "resolved depth";
    desc.format = VK_FORMAT_R32_SFLOAT;
    gpu.RecreateImage(depth_, desc);
    desc.name = "display color";
    desc.format = VK_FORMAT_R8G8B8A8_UNORM;
    gpu.RecreateImage(display_, desc);
    desc.name = "bloom pyramid";
    desc.format = kHdrFormat;
    desc.width = std::max(width / 2, 1u);
    desc.height = std::max(height / 2, 1u);
    desc.mips = kBloomLevels;
    while (desc.mips > 1 && (std::min(desc.width, desc.height) >> (desc.mips - 1)) < 4) --desc.mips;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
    desc.general = true;
    gpu.RecreateImage(bloom_, desc);
}

void PostProcess::ResolveDepth(Gpu& gpu, VkCommandBuffer cmd, GpuImage& source) {
    Gpu::Transition(cmd, source, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kFragment | kCompute, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    Gpu::Transition(cmd, depth_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, kOutput, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, true);
    BeginPass(cmd, {depth_.view, VK_ATTACHMENT_LOAD_OP_DONT_CARE, {}, {}, width_, height_});
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, depthResolve_);
    const struct { uint32_t source; int32_t samples; } push{source.sampled, static_cast<int32_t>(samples_)};
    gpu.Push(cmd, push);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    EndPass(cmd);
    Gpu::Transition(cmd, depth_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kFragment | kCompute, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
}

void PostProcess::ResolveColor(Gpu& gpu, VkCommandBuffer cmd, GpuImage& source) {
    Gpu::Transition(cmd, source, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kFragment, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    Gpu::Transition(cmd, hdr_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, kOutput, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, true);
    BeginPass(cmd, {hdr_.view, VK_ATTACHMENT_LOAD_OP_DONT_CARE, {}, {}, width_, height_});
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, resolve_);
    const struct { uint32_t source; int32_t samples; } push{source.sampled, static_cast<int32_t>(samples_)};
    gpu.Push(cmd, push);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    EndPass(cmd);
    Gpu::Transition(cmd, hdr_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kFragment | kCompute, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
}

void PostProcess::Analyze(Gpu& gpu, VkCommandBuffer cmd, VkDeviceAddress frame, uint32_t clouds, bool reset) {
    constexpr VkAccessFlags2 kReadWrite = VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    const uint32_t levels = bloom_.desc.mips;
    const auto extent = [](uint32_t v, uint32_t mip) { return std::max(v >> mip, 1u); };
    // The pyramid stays in the general layout so that one mip can be read while the next is written.
    Gpu::Transition(cmd, bloom_, VK_IMAGE_LAYOUT_GENERAL, kCompute, kReadWrite, true);
    const auto barrier = [&] { Gpu::MemoryBarrier(cmd, kCompute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, kCompute, kReadWrite); };
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, down_);
    for (uint32_t level = 0; level < levels; ++level) {
        const uint32_t w = extent(bloom_.desc.width, level), h = extent(bloom_.desc.height, level);
        const struct { uint32_t width, height, source, target; float mip; uint32_t first; } push{
            w, h, level == 0 ? hdr_.sampled : bloom_.sampled, bloom_.storage[level], level == 0 ? 0.0f : static_cast<float>(level - 1), level == 0 ? 1u : 0u};
        gpu.Push(cmd, push);
        vkCmdDispatch(cmd, (w + 7) / 8, (h + 7) / 8, 1);
        barrier();
    }
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, exposurePipeline_);
    const struct { VkDeviceAddress frame, exposure; uint32_t pyramid; float mip; uint32_t depth, clouds, reset; } adapt{
        frame, exposure_.address, bloom_.sampled, static_cast<float>(levels - 1), depth_.sampled, clouds, reset ? 1u : 0u};
    gpu.Push(cmd, adapt);
    vkCmdDispatch(cmd, 1, 1, 1);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, up_);
    for (uint32_t level = levels - 1; level-- > 0;) {
        const uint32_t w = extent(bloom_.desc.width, level), h = extent(bloom_.desc.height, level);
        const struct { uint32_t width, height, source, target; float mip, spread; } push{w, h, bloom_.sampled, bloom_.storage[level], static_cast<float>(level + 1), 0.62f};
        gpu.Push(cmd, push);
        vkCmdDispatch(cmd, (w + 7) / 8, (h + 7) / 8, 1);
        barrier();
    }
    Gpu::Transition(cmd, bloom_, VK_IMAGE_LAYOUT_GENERAL, kFragment, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    Gpu::MemoryBarrier(cmd, kCompute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, kFragment | kCompute, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
}

void PostProcess::ToneMap(Gpu& gpu, VkCommandBuffer cmd, VkDeviceAddress frame) {
    Gpu::Transition(cmd, display_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, kOutput, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, true);
    BeginPass(cmd, {display_.view, VK_ATTACHMENT_LOAD_OP_DONT_CARE, {}, {}, width_, height_});
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, tonemap_);
    const struct { VkDeviceAddress frame, exposure; uint32_t source, bloom; } push{frame, exposure_.address, hdr_.sampled, bloom_.sampled};
    gpu.Push(cmd, push);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    EndPass(cmd);
    Gpu::Transition(cmd, display_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kFragment, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
}

void PostProcess::Present(Gpu& gpu, VkCommandBuffer cmd) {
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, antialias_);
    const struct { uint32_t source; float x, y; } push{display_.sampled, 1.0f / static_cast<float>(width_), 1.0f / static_cast<float>(height_)};
    gpu.Push(cmd, push);
    vkCmdDraw(cmd, 3, 1, 0, 0);
}

}  // namespace bw
