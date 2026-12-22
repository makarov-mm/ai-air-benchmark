#include "render/terrain_renderer.h"

#include <bit>
#include <cstring>

#include "core/parallel.h"
#include "world/geography.h"
#include "world/terrain.h"

namespace bw {

uint32_t MipCount(uint32_t size) { return static_cast<uint32_t>(std::bit_width(size)); }

void BeginPass(VkCommandBuffer cmd, const PassTargets& t) {
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = t.color;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = t.colorLoad;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    depth.imageView = t.depth;
    depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    depth.loadOp = t.depthLoad;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depth.clearValue.depthStencil = {0.0f, 0};
    VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea = {{0, 0}, {t.width, t.height}};
    info.layerCount = 1;
    info.colorAttachmentCount = t.color ? 1u : 0u;
    info.pColorAttachments = t.color ? &color : nullptr;
    info.pDepthAttachment = t.depth ? &depth : nullptr;
    vkCmdBeginRendering(cmd, &info);
    const VkViewport viewport{0.0f, 0.0f, static_cast<float>(t.width), static_cast<float>(t.height), 0.0f, 1.0f};
    const VkRect2D scissor{{0, 0}, {t.width, t.height}};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);
}

void EndPass(VkCommandBuffer cmd) { vkCmdEndRendering(cmd); }

void GenerateMaterialArrays(Gpu& gpu, uint32_t set, uint32_t layers, uint32_t size, GpuImage& albedo, GpuImage& normal) {
    ImageDesc work;
    work.name = "material work";
    work.width = work.height = size;
    work.layers = layers;
    work.format = VK_FORMAT_R8G8B8A8_UNORM;
    work.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    GpuImage color = gpu.CreateImage(work), relief = gpu.CreateImage(work);

    ImageDesc target = work;
    target.mips = MipCount(size);
    target.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    target.name = "material color";
    target.format = VK_FORMAT_R8G8B8A8_SRGB;
    albedo = gpu.CreateImage(target);
    target.name = "material normal";
    target.format = VK_FORMAT_R8G8B8A8_UNORM;
    normal = gpu.CreateImage(target);

    const VkPipeline pipeline = gpu.CreateComputePipeline("materials.comp");
    for (uint32_t layer = 0; layer < layers; ++layer) {
        gpu.Immediate([&](VkCommandBuffer cmd) {
            gpu.BindGlobals(cmd);
            Gpu::Transition(cmd, color, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, layer == 0);
            Gpu::Transition(cmd, relief, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, layer == 0);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
            const struct { uint32_t size, albedo, normal, layer, set; } push{size, color.storage[0], relief.storage[0], layer, set};
            gpu.Push(cmd, push);
            vkCmdDispatch(cmd, (size + 7) / 8, (size + 7) / 8, 1);
        });
    }
    gpu.Immediate([&](VkCommandBuffer cmd) {
        for (auto [from, to] : {std::pair{&color, &albedo}, std::pair{&relief, &normal}}) {
            Gpu::Transition(cmd, *from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
            Gpu::Transition(cmd, *to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
            VkImageCopy copy{};
            copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, layers};
            copy.extent = {size, size, 1};
            vkCmdCopyImage(cmd, from->handle, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to->handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            gpu.GenerateMips(cmd, *to);
            Gpu::Transition(cmd, *to, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        }
    });
    gpu.DestroyPipeline(pipeline);
    gpu.DestroyImage(color);
    gpu.DestroyImage(relief);
}

GpuImage TerrainRenderer::BuildRoadMap(Gpu& gpu) const {
    // First channel: signed distance to the closest road edge, second channel: the same for paved roads only.
    std::vector<uint8_t> texels(static_cast<size_t>(kRoadWidth) * kRoadHeight * 2, 0);
    constexpr float kRange = 8.0f;
    for (const geo::Road& road : geo::Roads()) {
        const float half = road.width * 0.5f;
        for (size_t i = 0; i + 1 < road.points.size(); ++i) {
            const Vec2 a = road.points[i], d = road.points[i + 1] - a;
            const float reach = half + kRange;
            const auto column = [](float east) { return Clamp(static_cast<int>((east - kRoadEast) / kRoadTexel), 0, kRoadWidth - 1); };
            const auto row = [](float north) { return Clamp(static_cast<int>((north - kRoadSouth) / kRoadTexel), 0, kRoadHeight - 1); };
            for (int y = row(std::min(a.y, a.y + d.y) - reach); y <= row(std::max(a.y, a.y + d.y) + reach); ++y) {
                for (int x = column(std::min(a.x, a.x + d.x) - reach); x <= column(std::max(a.x, a.x + d.x) + reach); ++x) {
                    const Vec2 p{kRoadEast + (static_cast<float>(x) + 0.5f) * kRoadTexel, kRoadSouth + (static_cast<float>(y) + 0.5f) * kRoadTexel};
                    const float t = Saturate(Dot(p - a, d) / std::max(Dot(d, d), 1e-6f));
                    const float inside = Saturate((half - Length(p - a - d * t)) / (2.0f * kRange) + 0.5f);
                    const auto value = static_cast<uint8_t>(inside * 255.0f + 0.5f);
                    uint8_t* texel = &texels[(static_cast<size_t>(y) * kRoadWidth + static_cast<size_t>(x)) * 2];
                    texel[0] = std::max(texel[0], value);
                    if (road.paved) texel[1] = std::max(texel[1], value);
                }
            }
        }
    }
    ImageDesc desc;
    desc.name = "road map";
    desc.width = kRoadWidth;
    desc.height = kRoadHeight;
    desc.format = VK_FORMAT_R8G8_UNORM;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    desc.mips = 4;
    GpuImage image = gpu.CreateImage(desc);
    gpu.UploadImage(image, texels.data(), texels.size(), true);
    return image;
}

void TerrainRenderer::Initialize(Gpu& gpu, const Terrain& terrain, TextureTable& textures, VkSampleCountFlagBits samples, uint32_t textureSize) {
    constexpr VkImageUsageFlags kUsage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    const auto upload = [&](const char* name, uint32_t size, VkFormat format, const void* data, size_t bytes, bool mips) {
        ImageDesc desc;
        desc.name = name;
        desc.width = desc.height = size;
        desc.format = format;
        desc.usage = kUsage;
        desc.mips = mips ? MipCount(size) : 1;
        GpuImage image = gpu.CreateImage(desc);
        gpu.UploadImage(image, data, bytes, mips);
        return image;
    };
    constexpr uint32_t fine = Terrain::kFineCells, coarse = Terrain::kCoarseCells;
    heightFine_ = upload("terrain height", fine + 1, VK_FORMAT_R32_SFLOAT, terrain.FineHeights().data(), terrain.FineHeights().size() * 4, false);
    heightCoarse_ = upload("outer terrain height", coarse + 1, VK_FORMAT_R32_SFLOAT, terrain.CoarseHeights().data(), terrain.CoarseHeights().size() * 4, false);
    surfaceFine_ = upload("terrain surface", fine, VK_FORMAT_R8G8B8A8_UNORM, terrain.FineSurface().data(), terrain.FineSurface().size() * 4, true);
    surfaceCoarse_ = upload("outer terrain surface", coarse, VK_FORMAT_R8G8B8A8_UNORM, terrain.CoarseSurface().data(), terrain.CoarseSurface().size() * 4, true);
    shadow_ = upload("ridge shadow", Terrain::kHelperSize, VK_FORMAT_R32_SFLOAT, terrain.ShadowHeights().data(), terrain.ShadowHeights().size() * 4, false);
    shore_ = upload("shore distance", Terrain::kHelperSize, VK_FORMAT_R8_UNORM, terrain.ShoreDistance().data(), terrain.ShoreDistance().size(), false);

    // Normals at cell centers from the four surrounding heights
    const auto normals = [&](const std::vector<float>& heights, int cells, float cell) {
        std::vector<int16_t> out(static_cast<size_t>(cells) * static_cast<size_t>(cells) * 2);
        ParallelFor(cells, 32, [&](int begin, int end) {
            for (int z = begin; z < end; ++z) {
                for (int x = 0; x < cells; ++x) {
                    const size_t i = static_cast<size_t>(z) * static_cast<size_t>(cells + 1) + static_cast<size_t>(x), below = i + static_cast<size_t>(cells + 1);
                    const float dx = (heights[i + 1] + heights[below + 1] - heights[i] - heights[below]) / (2.0f * cell);
                    const float dz = (heights[below] + heights[below + 1] - heights[i] - heights[i + 1]) / (2.0f * cell);
                    const Vec3 n = Normalize(Vec3{-dx, 1.0f, -dz});
                    const size_t o = (static_cast<size_t>(z) * static_cast<size_t>(cells) + static_cast<size_t>(x)) * 2;
                    out[o] = static_cast<int16_t>(n.x * 32767.0f);
                    out[o + 1] = static_cast<int16_t>(n.z * 32767.0f);
                }
            }
        });
        return out;
    };
    {
        const std::vector<int16_t> data = normals(terrain.FineHeights(), fine, static_cast<float>(Terrain::kFineCell));
        normalFine_ = upload("terrain normal", fine, VK_FORMAT_R16G16_SNORM, data.data(), data.size() * 2, true);
    }
    {
        const std::vector<int16_t> data = normals(terrain.CoarseHeights(), coarse, static_cast<float>(Terrain::kCoarseCell));
        normalCoarse_ = upload("outer terrain normal", coarse, VK_FORMAT_R16G16_SNORM, data.data(), data.size() * 2, true);
    }
    GenerateMaterialArrays(gpu, 0, 10, textureSize, albedo_, normal_);
    roads_ = BuildRoadMap(gpu);
    textures.roadMap = roads_.sampled;

    textures.heightFine = heightFine_.sampled;
    textures.heightCoarse = heightCoarse_.sampled;
    textures.normalFine = normalFine_.sampled;
    textures.normalCoarse = normalCoarse_.sampled;
    textures.surfaceFine = surfaceFine_.sampled;
    textures.surfaceCoarse = surfaceCoarse_.sampled;
    textures.terrainShadow = shadow_.sampled;
    textures.shoreDistance = shore_.sampled;
    textures.groundAlbedo = albedo_.sampled;
    textures.groundNormal = normal_.sampled;

    // Elevation range of every quadtree node
    const int leaves = 1 << (kLevels - 1);
    bounds_.resize(kLevels);
    bounds_[0].resize(static_cast<size_t>(leaves) * static_cast<size_t>(leaves));
    ParallelFor(leaves, 4, [&](int begin, int end) {
        for (int z = begin; z < end; ++z) {
            for (int x = 0; x < leaves; ++x) {
                Bounds b{1e9f, -1e9f};
                constexpr int kProbe = 32;
                for (int j = -1; j <= kProbe + 1; ++j) {
                    for (int i = -1; i <= kProbe + 1; ++i) {
                        const double wx = Terrain::kCoarseMinX + (x + static_cast<double>(i) / kProbe) * kLeaf, wz = Terrain::kCoarseMinZ + (z + static_cast<double>(j) / kProbe) * kLeaf;
                        const float h = static_cast<float>(terrain.Height(wx, wz));
                        b = {std::min(b.lo, h), std::max(b.hi, h)};
                    }
                }
                bounds_[0][static_cast<size_t>(z) * static_cast<size_t>(leaves) + static_cast<size_t>(x)] = {b.lo - 2.0f, b.hi + 4.0f};
            }
        }
    });
    for (int level = 1; level < kLevels; ++level) {
        const int n = leaves >> level;
        const auto& child = bounds_[static_cast<size_t>(level) - 1];
        auto& parent = bounds_[static_cast<size_t>(level)];
        parent.resize(static_cast<size_t>(n) * static_cast<size_t>(n));
        for (int z = 0; z < n; ++z) {
            for (int x = 0; x < n; ++x) {
                Bounds b{1e9f, -1e9f};
                for (int k = 0; k < 4; ++k) {
                    const Bounds& c = child[static_cast<size_t>(z * 2 + k / 2) * static_cast<size_t>(n * 2) + static_cast<size_t>(x * 2 + k % 2)];
                    b = {std::min(b.lo, c.lo), std::max(b.hi, c.hi)};
                }
                parent[static_cast<size_t>(z) * static_cast<size_t>(n) + static_cast<size_t>(x)] = b;
            }
        }
    }

    std::vector<uint16_t> indices;
    for (int z = 0; z < kGrid; ++z) {
        for (int x = 0; x < kGrid; ++x) {
            const auto a = static_cast<uint16_t>(z * (kGrid + 1) + x), b = static_cast<uint16_t>(a + kGrid + 1);
            const uint16_t right = static_cast<uint16_t>(a + 1), corner = static_cast<uint16_t>(b + 1);
            for (const uint16_t i : {a, b, right, right, b, corner}) indices.push_back(i);
        }
    }
    indexCount_ = static_cast<uint32_t>(indices.size());
    indices_ = gpu.CreateStaticBuffer("terrain indices", std::span<const uint16_t>(indices), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);

    GraphicsPipelineDesc desc;
    desc.name = "terrain";
    desc.vertex = "terrain.vert";
    desc.fragment = "terrain.frag";
    desc.colors = {kHdrFormat};
    desc.depth = kDepthFormat;
    desc.samples = samples;
    main_ = gpu.CreateGraphicsPipeline(desc);
    desc.samples = VK_SAMPLE_COUNT_1_BIT;
    desc.cull = VK_CULL_MODE_FRONT_BIT;
    environment_ = gpu.CreateGraphicsPipeline(desc);
}

void TerrainRenderer::Shutdown(Gpu& gpu) {
    for (GpuImage* image : {&heightFine_, &heightCoarse_, &normalFine_, &normalCoarse_, &surfaceFine_, &surfaceCoarse_, &shadow_, &shore_, &albedo_, &normal_, &roads_}) gpu.DestroyImage(*image);
    gpu.DestroyBuffer(indices_);
    gpu.DestroyPipeline(main_);
    gpu.DestroyPipeline(environment_);
}

void TerrainRenderer::Select(const RenderView& view, int level, int x, int z, std::vector<Patch>& out) const {
    const int n = 1 << (kLevels - 1 - level);
    const Bounds& b = bounds_[static_cast<size_t>(level)][static_cast<size_t>(z) * static_cast<size_t>(n) + static_cast<size_t>(x)];
    if (b.hi < -1.0f) return;  // Completely below the sea
    const double size = kLeaf * (1 << level);
    const double ox = Terrain::kCoarseMinX + x * size, oz = Terrain::kCoarseMinZ + z * size;
    const Vec3 lo(Vec3d{ox, b.lo, oz} - view.camera), hi(Vec3d{ox + size, b.hi, oz + size} - view.camera);
    if (!view.frustum.Box(lo, hi)) return;
    const Vec3 nearest{Clamp(0.0f, lo.x, hi.x), Clamp(0.0f, lo.y, hi.y), Clamp(0.0f, lo.z, hi.z)};
    if (level > 0 && Length(nearest) < RangeOf(level - 1, view.detail)) {
        for (int k = 0; k < 4; ++k) Select(view, level - 1, x * 2 + k % 2, z * 2 + k / 2, out);
        return;
    }
    out.push_back({{static_cast<float>(ox), static_cast<float>(oz)}, static_cast<float>(size), static_cast<float>(RangeOf(level, view.detail))});
}

void TerrainRenderer::Draw(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view) {
    patches_.clear();
    Select(view, kLevels - 1, 0, 0, patches_);
    if (patches_.empty()) return;
    const Gpu::Upload upload = gpu.AllocateArray<Patch>(patches_.size());
    std::memcpy(upload.data, patches_.data(), patches_.size() * sizeof(Patch));
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, view.environment ? environment_ : main_);
    vkCmdBindIndexBuffer(cmd, indices_.handle, 0, VK_INDEX_TYPE_UINT16);
    const struct { VkDeviceAddress frame, patches; } push{view.frame, upload.address};
    gpu.Push(cmd, push);
    vkCmdDrawIndexed(cmd, indexCount_, static_cast<uint32_t>(patches_.size()), 0, 0, 0);
    if (view.statistics) view.statistics->Add(static_cast<uint64_t>(indexCount_ / 3) * patches_.size());
}

}  // namespace bw
