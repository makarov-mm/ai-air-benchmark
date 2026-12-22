#include "render/particle_renderer.h"

#include <algorithm>
#include <cstring>

namespace bw {

void ParticleRenderer::Initialize(Gpu& gpu, VkSampleCountFlagBits samples) {
    GraphicsPipelineDesc desc;
    desc.colors = {kHdrFormat};
    desc.depth = kDepthFormat;
    desc.samples = samples;
    desc.name = "particles";
    desc.vertex = "particle.vert";
    desc.fragment = "particle.frag";
    desc.cull = VK_CULL_MODE_NONE;
    desc.depthWrite = false;
    desc.blend = Blend::Premultiplied;
    particle_ = gpu.CreateGraphicsPipeline(desc);
    desc.name = "fragments";
    desc.vertex = "chunk.vert";
    desc.fragment = "chunk.frag";
    desc.depthWrite = true;
    desc.blend = Blend::None;
    chunk_ = gpu.CreateGraphicsPipeline(desc);
    order_.reserve(kCapacity);
}

void ParticleRenderer::Shutdown(Gpu& gpu) {
    gpu.DestroyPipeline(particle_);
    gpu.DestroyPipeline(chunk_);
}

void ParticleRenderer::Prepare(Gpu& gpu, const SceneView& scene) {
    order_.clear();
    next_ = 0;
    const size_t count = std::min(scene.particles.size(), kCapacity);
    for (size_t i = 0; i < count; ++i) order_.push_back({Length(scene.particles[i].position), static_cast<uint32_t>(i)});
    std::sort(order_.begin(), order_.end(), [](const Entry& a, const Entry& b) { return a.distance > b.distance; });
    particles_ = gpu.AllocateArray<ParticleView>(count);
    auto* out = static_cast<ParticleView*>(particles_.data);
    for (size_t i = 0; i < count; ++i) out[i] = scene.particles[order_[i].index];
    chunkCount_ = static_cast<uint32_t>(std::min<size_t>(scene.chunks.size(), 2048));
    chunks_ = gpu.AllocateArray<ChunkView>(chunkCount_);
    std::memcpy(chunks_.data, scene.chunks.data(), chunkCount_ * sizeof(ChunkView));
}

void ParticleRenderer::DrawChunks(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view) const {
    if (chunkCount_ == 0 || view.environment) return;
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, chunk_);
    const struct { VkDeviceAddress frame, chunks; } push{view.frame, chunks_.address};
    gpu.Push(cmd, push);
    vkCmdDraw(cmd, 36, chunkCount_, 0, 0);
    if (view.statistics) view.statistics->Add(12ull * chunkCount_);
}

void ParticleRenderer::DrawBeyond(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view, float distance, uint32_t depth) {
    const size_t first = next_;
    while (next_ < order_.size() && order_[next_].distance > distance) ++next_;
    if (next_ == first) return;
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, particle_);
    const struct { VkDeviceAddress frame, particles; uint32_t depth; } push{view.frame, particles_.address, depth};
    gpu.Push(cmd, push);
    vkCmdDraw(cmd, 6, static_cast<uint32_t>(next_ - first), 0, static_cast<uint32_t>(first));
    if (view.statistics) view.statistics->Add(2 * (next_ - first));
}

}  // namespace bw
