#include "render/scenery_renderer.h"

#include <cstring>

#include "core/random.h"
#include "render/terrain_renderer.h"

namespace bw {

void SceneryRenderer::Initialize(Gpu& gpu, const Scenery& scenery, TextureTable& textures, VkSampleCountFlagBits samples, uint32_t textureSize) {
    const SceneryMesh mesh = BuildSceneryMesh(scenery);
    vertices_ = gpu.CreateStaticBuffer("scenery vertices", std::span<const SceneryVertex>(mesh.vertices), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    indices_ = gpu.CreateStaticBuffer("scenery indices", std::span<const uint32_t>(mesh.indices), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    batches_ = mesh.batches;
    uint32_t seed = 0;
    for (const WallSegment& wall : scenery.Walls()) walls_.push_back({wall.a, wall.b, wall.kind | (Hash(++seed, 3u, 5u) << 8)});
    GenerateMaterialArrays(gpu, 1, 10, textureSize, albedo_, normal_);
    textures.sceneryAlbedo = albedo_.sampled;
    textures.sceneryNormal = normal_.sampled;

    GraphicsPipelineDesc desc;
    desc.name = "scenery";
    desc.vertex = "scenery.vert";
    desc.fragment = "scenery.frag";
    desc.colors = {kHdrFormat};
    desc.depth = kDepthFormat;
    desc.samples = samples;
    main_ = gpu.CreateGraphicsPipeline(desc);
    desc.name = "walls";
    desc.vertex = "wall.vert";
    wall_ = gpu.CreateGraphicsPipeline(desc);
    desc.name = "scenery reflection";
    desc.vertex = "scenery.vert";
    desc.samples = VK_SAMPLE_COUNT_1_BIT;
    desc.cull = VK_CULL_MODE_FRONT_BIT;
    environment_ = gpu.CreateGraphicsPipeline(desc);

    GraphicsPipelineDesc shadow;
    shadow.name = "scenery shadow";
    shadow.vertex = "scenery_depth.vert";
    shadow.depth = kDepthFormat;
    shadow.cull = VK_CULL_MODE_NONE;
    shadow.depthBias = true;
    shadow.depthClamp = true;
    depth_ = gpu.CreateGraphicsPipeline(shadow);
}

void SceneryRenderer::Shutdown(Gpu& gpu) {
    gpu.DestroyBuffer(vertices_);
    gpu.DestroyBuffer(indices_);
    gpu.DestroyImage(albedo_);
    gpu.DestroyImage(normal_);
    for (const VkPipeline pipeline : {main_, environment_, depth_, wall_}) gpu.DestroyPipeline(pipeline);
}

void SceneryRenderer::Draw(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view) {
    const Vec3 camera(view.camera);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, view.environment ? environment_ : main_);
    vkCmdBindIndexBuffer(cmd, indices_.handle, 0, VK_INDEX_TYPE_UINT32);
    const struct { VkDeviceAddress frame, vertices; } push{view.frame, vertices_.address};
    gpu.Push(cmd, push);
    for (const SceneryBatch& batch : batches_) {
        const Vec3 lo = batch.lo - camera, hi = batch.hi - camera;
        const Vec3 nearest{Clamp(0.0f, lo.x, hi.x), Clamp(0.0f, lo.y, hi.y), Clamp(0.0f, lo.z, hi.z)};
        if (Length(nearest) > batch.reach * (view.environment ? 0.35f : 1.0f) || !view.frustum.Box(lo, hi)) continue;
        vkCmdDrawIndexed(cmd, batch.indexCount, 1, batch.firstIndex, 0, 0);
        if (view.statistics) view.statistics->Add(batch.indexCount / 3);
    }
    if (view.environment) return;

    // Near walls get cap stones, posts and wires, distant ones a single box.
    nearWalls_.clear();
    farWalls_.clear();
    constexpr float kNear = 380.0f, kFar = 3800.0f;
    for (const WallInstance& wall : walls_) {
        const Vec3 center = (wall.a + wall.b) * 0.5f - camera;
        const float distance = Length(center);
        const bool fence = (wall.kind & 255u) == 1u;
        if (distance > (fence ? 700.0f : kFar) || !view.frustum.Sphere(center, 7.0f)) continue;
        (distance < kNear || fence ? nearWalls_ : farWalls_).push_back(wall);
    }
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, wall_);
    for (const bool close : {true, false}) {
        const std::vector<WallInstance>& list = close ? nearWalls_ : farWalls_;
        if (list.empty()) continue;
        const Gpu::Upload upload = gpu.AllocateArray<WallInstance>(list.size());
        std::memcpy(upload.data, list.data(), list.size() * sizeof(WallInstance));
        const struct { VkDeviceAddress frame, walls; } wallPush{view.frame, upload.address};
        gpu.Push(cmd, wallPush);
        const uint32_t vertices = close ? 36 * 5 : 36;
        vkCmdDraw(cmd, vertices, static_cast<uint32_t>(list.size()), 0, 0);
        if (view.statistics) view.statistics->Add(static_cast<uint64_t>(vertices / 3) * list.size());
    }
}

void SceneryRenderer::DrawShadow(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view) const {
    const Vec3 camera(view.camera);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, depth_);
    vkCmdBindIndexBuffer(cmd, indices_.handle, 0, VK_INDEX_TYPE_UINT32);
    const struct { VkDeviceAddress frame, vertices; uint32_t cascade; } push{view.frame, vertices_.address, static_cast<uint32_t>(view.cascade)};
    gpu.Push(cmd, push);
    for (const SceneryBatch& batch : batches_) {
        if (!view.frustum.Box(batch.lo - camera, batch.hi - camera)) continue;
        vkCmdDrawIndexed(cmd, batch.indexCount, 1, batch.firstIndex, 0, 0);
        if (view.statistics) view.statistics->Add(batch.indexCount / 3);
    }
}

}  // namespace bw
