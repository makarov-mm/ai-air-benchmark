#include "render/hud_renderer.h"

#include <cstring>

namespace bw {

void HudRenderer::Initialize(Gpu& gpu, const Font& font, VkFormat format) {
    ImageDesc desc;
    desc.name = "font";
    desc.width = static_cast<uint32_t>(Font::AtlasWidth());
    desc.height = static_cast<uint32_t>(Font::AtlasHeight());
    desc.format = VK_FORMAT_R8_UNORM;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    atlas_ = gpu.CreateImage(desc);
    gpu.UploadImage(atlas_, font.Atlas().data(), font.Atlas().size(), false);
    GraphicsPipelineDesc pipeline;
    pipeline.name = "hud";
    pipeline.vertex = "hud.vert";
    pipeline.fragment = "hud.frag";
    pipeline.colors = {format};
    pipeline.cull = VK_CULL_MODE_NONE;
    pipeline.blend = Blend::Alpha;
    pipeline_ = gpu.CreateGraphicsPipeline(pipeline);
}

void HudRenderer::Shutdown(Gpu& gpu) {
    gpu.DestroyImage(atlas_);
    gpu.DestroyPipeline(pipeline_);
}

void HudRenderer::Draw(Gpu& gpu, VkCommandBuffer cmd, const Canvas& canvas) const {
    const std::vector<HudShape>& shapes = canvas.Shapes();
    if (shapes.empty()) return;
    const Gpu::Upload upload = gpu.AllocateArray<HudShape>(shapes.size());
    std::memcpy(upload.data, shapes.data(), shapes.size() * sizeof(HudShape));
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    const struct { VkDeviceAddress shapes; Vec2 viewport; uint32_t font; } push{upload.address, {canvas.Width(), canvas.Height()}, atlas_.sampled};
    gpu.Push(cmd, push);
    vkCmdDraw(cmd, 6, static_cast<uint32_t>(shapes.size()), 0, 0);
}

}  // namespace bw
