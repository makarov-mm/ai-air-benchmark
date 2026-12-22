#include "render/vegetation_renderer.h"

#include <cstring>

#include "core/random.h"
#include "render/model_builder.h"
#include "render/terrain_renderer.h"
#include "world/terrain.h"

namespace bw {
namespace {

static_assert(sizeof(Tree) == 24, "The tree instances are read directly by shaders/tree_common.glsl");

/// Collects the parts of one normalized tree of height one.
class TreeMesh {
public:
    TreeMesh(std::vector<SceneryVertex>& vertices, std::vector<uint32_t>& indices) : vertices_(vertices), indices_(indices) {}

    uint32_t Add(const Vec3& p, const Vec3& n, Vec2 uv, uint32_t layer, uint32_t motion, float shade) {
        const auto tint = static_cast<uint32_t>(std::lround(Saturate(shade * 0.5f) * 255.0f));
        vertices_.push_back({p, PackNormal(n), uv, layer | (motion << 5) | (tint << 8) | (tint << 16) | (tint << 24)});
        return static_cast<uint32_t>(vertices_.size() - 1);
    }
    void Card(const Vec3& center, const Vec3& right, const Vec3& up, const Vec3& normal, uint32_t layer, float shade) {
        const uint32_t i = Add(center - right - up, normal, {0, 1}, layer, 1, shade);
        Add(center + right - up, normal, {1, 1}, layer, 1, shade);
        Add(center + right + up, normal, {1, 0}, layer, 1, shade);
        Add(center - right + up, normal, {0, 0}, layer, 1, shade);
        for (const uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) indices_.push_back(i + k);
    }
    void Branch(const Vec3& a, const Vec3& b, float ra, float rb, int sides) {
        const Vec3 d = Normalize(b - a), u = AnyPerpendicular(d), v = Cross(d, u);
        const uint32_t base = static_cast<uint32_t>(vertices_.size());
        for (int s = 0; s <= sides; ++s) {
            const float angle = 2.0f * kPiF * static_cast<float>(s) / static_cast<float>(sides);
            const Vec3 n = u * std::cos(angle) + v * std::sin(angle);
            const float x = static_cast<float>(s) / static_cast<float>(sides);
            Add(a + n * ra, n, {x, 0.0f}, 3, 0, 1.0f);
            Add(b + n * rb, n, {x, Distance(a, b) * 6.0f}, 3, 0, 1.0f);
        }
        for (int s = 0; s < sides; ++s) {
            const uint32_t i = base + static_cast<uint32_t>(s) * 2;
            for (const uint32_t k : {0u, 2u, 1u, 1u, 2u, 3u}) indices_.push_back(i + k);
        }
    }

private:
    std::vector<SceneryVertex>& vertices_;
    std::vector<uint32_t>& indices_;
};

void BuildBroadleaf(TreeMesh& mesh, Random& random, bool shrub) {
    const Vec3 center = shrub ? Vec3{0, 0.48f, 0} : Vec3{0, 0.615f, 0}, radius = shrub ? Vec3{0.50f, 0.46f, 0.50f} : Vec3{0.305f, 0.355f, 0.305f};
    if (!shrub) {
        mesh.Branch({0, -0.03f, 0}, {0.008f, 0.22f, 0.004f}, 0.030f, 0.021f, 8);
        mesh.Branch({0.008f, 0.22f, 0.004f}, {0.0f, 0.62f, 0.012f}, 0.021f, 0.009f, 7);
    }
    const int lumps = shrub ? 7 : 11, cards = shrub ? 9 : 12;
    for (int i = 0; i < lumps; ++i) {
        const float a = 2.0f * kPiF * (static_cast<float>(i) * 0.618034f + random.Range(-0.05f, 0.05f));
        const float h = i == 0 ? 0.62f : Lerp(-0.72f, 0.72f, static_cast<float>(i) / static_cast<float>(lumps));
        const float spread = i == 0 ? 0.0f : 0.60f * std::sqrt(std::max(1.0f - h * h * 0.8f, 0.1f));
        const Vec3 lump = center + Vec3{std::cos(a) * spread * radius.x, h * radius.y * 0.72f, std::sin(a) * spread * radius.z};
        const float size = radius.x * random.Range(0.46f, 0.60f);
        if (!shrub && i > 0) mesh.Branch({0.004f, Lerp(0.20f, 0.50f, static_cast<float>(i) / static_cast<float>(lumps)), 0.006f}, lump, 0.010f, 0.003f, 5);
        for (int c = 0; c < cards; ++c) {
            // Even directions over the sphere, biased upward
            const float y = 1.0f - 1.75f * (static_cast<float>(c) + 0.5f) / static_cast<float>(cards), b = static_cast<float>(c) * 2.399963f + a;
            const float r = std::sqrt(std::max(1.0f - y * y, 0.0f));
            const Vec3 d{std::cos(b) * r, y, std::sin(b) * r};
            const Vec3 at = lump + d * (size * random.Range(0.55f, 0.85f));
            const Vec3 out = Normalize(Vec3{(at.x - center.x) / radius.x, (at.y - center.y) / radius.y, (at.z - center.z) / radius.z}, Vec3{0, 1, 0});
            const Vec3 normal = Normalize(out * 0.65f + d * 0.55f + Vec3{0, 0.12f, 0});
            // Cards face partly outward and partly in random directions so that the crown looks full from every side.
            const Vec3 facing = Normalize(d + Vec3{random.Range(-0.7f, 0.7f), random.Range(-0.5f, 0.7f), random.Range(-0.7f, 0.7f)});
            const Vec3 right = AnyPerpendicular(facing), up = Cross(facing, right);
            const float turn = random.Range(0.0f, 2.0f * kPiF), extent = size * random.Range(0.62f, 0.86f);
            const float depth = Saturate(Length(Vec3{(at.x - center.x) / radius.x, (at.y - center.y) / radius.y, (at.z - center.z) / radius.z}));
            const float shade = Lerp(0.50f, 1.12f, depth * 0.6f + 0.4f * Saturate((at.y - center.y) / radius.y * 0.5f + 0.5f));
            mesh.Card(at, (right * std::cos(turn) + up * std::sin(turn)) * extent, (up * std::cos(turn) - right * std::sin(turn)) * extent, normal, shrub ? 2 : 0, shade);
        }
    }
}

void BuildConifer(TreeMesh& mesh, Random& random) {
    mesh.Branch({0, -0.03f, 0}, {0, 0.5f, 0}, 0.020f, 0.011f, 7);
    mesh.Branch({0, 0.5f, 0}, {0, 0.97f, 0}, 0.011f, 0.002f, 5);
    constexpr int kLevels = 17;
    for (int level = 0; level < kLevels; ++level) {
        const float t = static_cast<float>(level) / (kLevels - 1), y = Lerp(0.11f, 0.95f, std::pow(t, 0.92f));
        const float reach = 0.215f * std::pow(1.0f - t, 0.78f) + 0.030f;
        const int count = t < 0.7f ? 7 : 5;
        for (int i = 0; i < count; ++i) {
            const float a = 2.0f * kPiF * (static_cast<float>(i) / static_cast<float>(count) + static_cast<float>(level) * 0.31f) + random.Range(-0.2f, 0.2f);
            const float length = reach * random.Range(0.82f, 1.12f), droop = Lerp(0.42f, -0.15f, t) + random.Range(-0.08f, 0.08f);
            const Vec3 out{std::cos(a), 0, std::sin(a)}, along = Normalize(out - Vec3{0, droop, 0}), side = Cross(Vec3{0, 1, 0}, out);
            const Vec3 middle = Vec3{0, y, 0} + along * (length * 0.5f);
            // Two crossed cards per branch give it some volume.
            const Vec3 normal = Normalize(out * 0.75f + Vec3{0, 0.62f, 0});
            const float shade = Lerp(0.62f, 1.10f, t * 0.5f + 0.5f * random.Unit());
            const float width = length * 0.46f;
            mesh.Card(middle, along * (length * 0.5f), side * width, normal, 1, shade);
            mesh.Card(middle, along * (length * 0.5f), Normalize(side * 0.45f + Cross(along, side) * 0.9f) * (width * 0.62f), normal, 1, shade * 0.88f);
        }
    }
    for (int i = 0; i < 3; ++i) {
        const float a = kPiF * static_cast<float>(i) / 3.0f;
        mesh.Card({0, 0.955f, 0}, {0, 0.055f, 0}, {std::cos(a) * 0.030f, 0, std::sin(a) * 0.030f}, {std::sin(a) * 0.3f, 0.95f, std::cos(a) * 0.3f}, 1, 1.05f);
    }
}

}  // namespace

void VegetationRenderer::BuildMeshes(Gpu& gpu) {
    std::vector<SceneryVertex> vertices;
    std::vector<uint32_t> indices;
    for (int kind = 0; kind < kKinds; ++kind) {
        Random random(kWorldSeed, 600u + static_cast<uint32_t>(kind));
        TreeMesh mesh(vertices, indices);
        const auto first = static_cast<uint32_t>(indices.size());
        if (kind == 1) BuildConifer(mesh, random);
        else BuildBroadleaf(mesh, random, kind == 2);
        meshes_[static_cast<size_t>(kind)] = {first, static_cast<uint32_t>(indices.size()) - first};
    }
    vertices_ = gpu.CreateStaticBuffer("tree vertices", std::span<const SceneryVertex>(vertices), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    indices_ = gpu.CreateStaticBuffer("tree indices", std::span<const uint32_t>(indices), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
}

void VegetationRenderer::CapturePictures(Gpu& gpu, uint32_t frameSize) {
    constexpr uint32_t kViews = 8, kTilts = 3;
    constexpr float kElevation[kTilts] = {0.07f, 0.56f, 1.18f};
    ImageDesc desc;
    desc.width = frameSize * kViews;
    desc.height = frameSize * kTilts;
    desc.layers = kKinds;
    desc.mips = 5;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    desc.name = "tree picture color";
    desc.format = VK_FORMAT_R8G8B8A8_SRGB;
    pictureColor_ = gpu.CreateImage(desc);
    desc.name = "tree picture normal";
    desc.format = VK_FORMAT_R8G8B8A8_UNORM;
    pictureNormal_ = gpu.CreateImage(desc);
    ImageDesc depthDesc;
    depthDesc.name = "tree picture depth";
    depthDesc.width = desc.width;
    depthDesc.height = desc.height;
    depthDesc.format = kDepthFormat;
    depthDesc.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    GpuImage depth = gpu.CreateImage(depthDesc);

    GraphicsPipelineDesc pipeline;
    pipeline.name = "tree picture";
    pipeline.vertex = "impostor_bake.vert";
    pipeline.fragment = "impostor_bake.frag";
    pipeline.colors = {pictureColor_.desc.format, pictureNormal_.desc.format};
    pipeline.depth = kDepthFormat;
    pipeline.cull = VK_CULL_MODE_NONE;
    const VkPipeline capture = gpu.CreateGraphicsPipeline(pipeline);
    gpu.Immediate([&](VkCommandBuffer cmd) {
        gpu.BindGlobals(cmd);
        for (GpuImage* image : {&pictureColor_, &pictureNormal_}) {
            Gpu::Transition(cmd, *image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, true);
        }
        for (uint32_t kind = 0; kind < kKinds; ++kind) {
            Gpu::Transition(cmd, depth, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT, true);
            std::array<VkRenderingAttachmentInfo, 2> targets{};
            for (size_t i = 0; i < 2; ++i) {
                targets[i] = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                targets[i].imageView = (i == 0 ? pictureColor_ : pictureNormal_).layerViews[kind];
                targets[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                targets[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
                targets[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            }
            VkRenderingAttachmentInfo depthTarget{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            depthTarget.imageView = depth.view;
            depthTarget.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
            depthTarget.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            depthTarget.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
            info.renderArea = {{0, 0}, {desc.width, desc.height}};
            info.layerCount = 1;
            info.colorAttachmentCount = 2;
            info.pColorAttachments = targets.data();
            info.pDepthAttachment = &depthTarget;
            vkCmdBeginRendering(cmd, &info);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, capture);
            vkCmdBindIndexBuffer(cmd, indices_.handle, 0, VK_INDEX_TYPE_UINT32);
            for (uint32_t tilt = 0; tilt < kTilts; ++tilt) {
                for (uint32_t view = 0; view < kViews; ++view) {
                    const VkViewport viewport{static_cast<float>(view * frameSize), static_cast<float>(tilt * frameSize), static_cast<float>(frameSize), static_cast<float>(frameSize), 0.0f, 1.0f};
                    const VkRect2D scissor{{static_cast<int32_t>(view * frameSize), static_cast<int32_t>(tilt * frameSize)}, {frameSize, frameSize}};
                    vkCmdSetViewport(cmd, 0, 1, &viewport);
                    vkCmdSetScissor(cmd, 0, 1, &scissor);
                    const float angle = 2.0f * kPiF * static_cast<float>(view) / kViews, elevation = kElevation[tilt];
                    const Vec3 toward{std::sin(angle) * std::cos(elevation), std::sin(elevation), std::cos(angle) * std::cos(elevation)};
                    const Vec3 right = Normalize(Cross(Vec3{0, 1, 0}, toward)), up = Cross(toward, right);
                    const struct { VkDeviceAddress vertices; Vec3 right, up, toward; uint32_t foliage; } push{vertices_.address, right, up, toward, foliage_.sampled};
                    gpu.Push(cmd, push);
                    vkCmdDrawIndexed(cmd, meshes_[kind].count, 1, meshes_[kind].first, 0, 0);
                }
            }
            vkCmdEndRendering(cmd);
        }
        for (GpuImage* image : {&pictureColor_, &pictureNormal_}) {
            Gpu::Transition(cmd, *image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
            gpu.GenerateMips(cmd, *image);
            Gpu::Transition(cmd, *image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        }
    });
    gpu.DestroyPipeline(capture);
    gpu.DestroyImage(depth);
}

void VegetationRenderer::Initialize(Gpu& gpu, const Scenery& scenery, const Terrain& terrain, TextureTable& textures, VkSampleCountFlagBits samples, uint32_t textureSize) {
    scenery_ = &scenery;
    terrain_ = &terrain;
    trees_ = gpu.CreateStaticBuffer("trees", std::span<const Tree>(scenery.Trees()), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    BuildMeshes(gpu);

    // Leaf textures are written as sRGB-encoded values and copied into an sRGB image with mip maps.
    constexpr uint32_t kLayers = 4;
    ImageDesc desc;
    desc.width = desc.height = textureSize;
    desc.layers = kLayers;
    desc.format = VK_FORMAT_R8G8B8A8_UNORM;
    desc.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    desc.name = "leaf work";
    GpuImage work = gpu.CreateImage(desc);
    desc.name = "leaves";
    desc.format = VK_FORMAT_R8G8B8A8_SRGB;
    desc.mips = MipCount(textureSize);
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    foliage_ = gpu.CreateImage(desc);
    const VkPipeline paint = gpu.CreateComputePipeline("foliage.comp");
    gpu.Immediate([&](VkCommandBuffer cmd) {
        gpu.BindGlobals(cmd);
        Gpu::Transition(cmd, work, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, true);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, paint);
        for (uint32_t layer = 0; layer < kLayers; ++layer) {
            const struct { uint32_t size, target, layer; } push{textureSize, work.storage[0], layer};
            gpu.Push(cmd, push);
            vkCmdDispatch(cmd, (textureSize + 7) / 8, (textureSize + 7) / 8, 1);
        }
        Gpu::Transition(cmd, work, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        Gpu::Transition(cmd, foliage_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
        VkImageCopy copy{};
        copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, kLayers};
        copy.extent = {textureSize, textureSize, 1};
        vkCmdCopyImage(cmd, work.handle, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, foliage_.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        gpu.GenerateMips(cmd, foliage_);
        Gpu::Transition(cmd, foliage_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    });
    gpu.DestroyPipeline(paint);
    gpu.DestroyImage(work);
    textures.foliage = foliage_.sampled;
    CapturePictures(gpu, std::max(textureSize / 2, 64u));

    GraphicsPipelineDesc tree;
    tree.name = "trees";
    tree.vertex = "tree.vert";
    tree.fragment = "tree.frag";
    tree.colors = {kHdrFormat};
    tree.depth = kDepthFormat;
    tree.samples = samples;
    tree.cull = VK_CULL_MODE_NONE;
    tree.alphaToCoverage = samples != VK_SAMPLE_COUNT_1_BIT;
    tree.constants = {0};
    tree_ = gpu.CreateGraphicsPipeline(tree);
    tree.name = "tree pictures";
    tree.vertex = "impostor.vert";
    tree.fragment = "impostor.frag";
    picture_ = gpu.CreateGraphicsPipeline(tree);
    tree.samples = VK_SAMPLE_COUNT_1_BIT;
    tree.alphaToCoverage = false;
    pictureEnvironment_ = gpu.CreateGraphicsPipeline(tree);

    GraphicsPipelineDesc shadow;
    shadow.depth = kDepthFormat;
    shadow.cull = VK_CULL_MODE_NONE;
    shadow.depthBias = true;
    shadow.depthClamp = true;
    shadow.constants = {1};
    shadow.name = "tree shadow";
    shadow.vertex = "tree.vert";
    shadow.fragment = "tree_depth.frag";
    treeDepth_ = gpu.CreateGraphicsPipeline(shadow);
    shadow.name = "tree picture shadow";
    shadow.vertex = "impostor.vert";
    shadow.fragment = "impostor_depth.frag";
    pictureDepth_ = gpu.CreateGraphicsPipeline(shadow);

    GraphicsPipelineDesc grass;
    grass.name = "grass";
    grass.vertex = "grass.vert";
    grass.fragment = "grass.frag";
    grass.colors = {kHdrFormat};
    grass.depth = kDepthFormat;
    grass.samples = samples;
    grass.cull = VK_CULL_MODE_NONE;
    grass_ = gpu.CreateGraphicsPipeline(grass);
}

void VegetationRenderer::Shutdown(Gpu& gpu) {
    for (GpuBuffer* buffer : {&trees_, &vertices_, &indices_}) gpu.DestroyBuffer(*buffer);
    for (GpuImage* image : {&foliage_, &pictureColor_, &pictureNormal_}) gpu.DestroyImage(*image);
    for (const VkPipeline pipeline : {tree_, treeDepth_, picture_, pictureEnvironment_, pictureDepth_, grass_}) gpu.DestroyPipeline(pipeline);
}

void VegetationRenderer::Prepare(Gpu& gpu, const RenderView& view) {
    constexpr uint32_t kCapacity = 1536;
    nearCounts_.fill(0);
    for (Gpu::Upload& upload : nearTrees_) upload = gpu.AllocateArray<Tree>(kCapacity);
    const Vec3 camera(view.camera);
    for (const TreeCell& cell : scenery_->TreeCells()) {
        const Vec3 lo = cell.lo - camera, hi = cell.hi - camera;
        const Vec3 nearest{Clamp(0.0f, lo.x, hi.x), Clamp(0.0f, lo.y, hi.y), Clamp(0.0f, lo.z, hi.z)};
        if (Length(nearest) > kNearRadius * 1.15f) continue;
        for (uint32_t i = cell.first; i < cell.first + cell.count; ++i) {
            const Tree& tree = scenery_->Trees()[i];
            const Vec3 center = tree.position - camera + Vec3{0, tree.height * 0.5f, 0};
            // The same staggered radius hides the picture in shaders/impostor.vert.
            const float radius = kNearRadius * (0.85f + 0.30f * static_cast<float>(tree.tint) / 255.0f);
            if (LengthSq(center) >= radius * radius) continue;
            uint32_t& count = nearCounts_[tree.kind];
            if (count < kCapacity) static_cast<Tree*>(nearTrees_[tree.kind].data)[count++] = tree;
        }
    }
}

void VegetationRenderer::DrawPictures(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view, VkPipeline pipeline, float nearRadius, float reach) {
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    const struct { VkDeviceAddress frame, trees; float nearRadius; uint32_t cascade, albedo, normal; } push{
        view.frame, trees_.address, nearRadius, static_cast<uint32_t>(view.cascade), pictureColor_.sampled, pictureNormal_.sampled};
    gpu.Push(cmd, push);
    const Vec3 camera(view.camera);
    Range run;
    const auto flush = [&] {
        if (run.count == 0) return;
        vkCmdDraw(cmd, 6, run.count, 0, run.first);
        if (view.statistics) view.statistics->Add(static_cast<uint64_t>(run.count) * 2);
        run.count = 0;
    };
    for (const TreeCell& cell : scenery_->TreeCells()) {
        const Vec3 lo = cell.lo - camera, hi = cell.hi - camera;
        const Vec3 nearest{Clamp(0.0f, lo.x, hi.x), Clamp(0.0f, lo.y, hi.y), Clamp(0.0f, lo.z, hi.z)};
        if (Length(nearest) > reach || !view.frustum.Box(lo, hi)) continue;
        if (run.count > 0 && run.first + run.count == cell.first) {
            run.count += cell.count;
        } else {
            flush();
            run = {cell.first, cell.count};
        }
    }
    flush();
}

void VegetationRenderer::Draw(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view) {
    if (view.environment) {
        DrawPictures(gpu, cmd, view, pictureEnvironment_, 0.0f, 1600.0f);
        return;
    }
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, tree_);
    vkCmdBindIndexBuffer(cmd, indices_.handle, 0, VK_INDEX_TYPE_UINT32);
    for (size_t kind = 0; kind < kKinds; ++kind) {
        if (nearCounts_[kind] == 0) continue;
        const struct { VkDeviceAddress frame, vertices, trees; uint32_t cascade; } push{view.frame, vertices_.address, nearTrees_[kind].address, 0};
        gpu.Push(cmd, push);
        vkCmdDrawIndexed(cmd, meshes_[kind].count, nearCounts_[kind], meshes_[kind].first, 0, 0);
        if (view.statistics) view.statistics->Add(static_cast<uint64_t>(meshes_[kind].count / 3) * nearCounts_[kind]);
    }
    DrawPictures(gpu, cmd, view, picture_, kNearRadius, 14000.0f);

    // Grass exists only around a low camera.
    const double above = view.camera.y - terrain_->Height(view.camera);
    if (above > 45.0) return;
    constexpr uint32_t kColumns = 190;
    constexpr float kCell = 0.55f, kBlades = 6;
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, grass_);
    const float half = kCell * kColumns * 0.5f;
    const struct { VkDeviceAddress frame; Vec2 origin; float cell; uint32_t columns; } push{
        view.frame, {static_cast<float>(view.camera.x) - half, static_cast<float>(view.camera.z) - half}, kCell, kColumns};
    gpu.Push(cmd, push);
    vkCmdDraw(cmd, static_cast<uint32_t>(kBlades) * 9, kColumns * kColumns, 0, 0);
    if (view.statistics) view.statistics->Add(static_cast<uint64_t>(kBlades) * 3 * kColumns * kColumns);
}

void VegetationRenderer::DrawShadow(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view) {
    if (view.cascade == 0) return;
    if (view.cascade == 1) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, treeDepth_);
        vkCmdBindIndexBuffer(cmd, indices_.handle, 0, VK_INDEX_TYPE_UINT32);
        for (size_t kind = 0; kind < kKinds; ++kind) {
            if (nearCounts_[kind] == 0) continue;
            const struct { VkDeviceAddress frame, vertices, trees; uint32_t cascade; } push{view.frame, vertices_.address, nearTrees_[kind].address, static_cast<uint32_t>(view.cascade)};
            gpu.Push(cmd, push);
            vkCmdDrawIndexed(cmd, meshes_[kind].count, nearCounts_[kind], meshes_[kind].first, 0, 0);
            if (view.statistics) view.statistics->Add(static_cast<uint64_t>(meshes_[kind].count / 3) * nearCounts_[kind]);
        }
        return;
    }
    DrawPictures(gpu, cmd, view, pictureDepth_, 0.0f, 1e9f);
}

}  // namespace bw
