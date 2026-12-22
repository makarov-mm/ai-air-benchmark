#include "render/ocean_renderer.h"

#include "render/terrain_renderer.h"

namespace bw {

void OceanRenderer::Initialize(Gpu& gpu, TextureTable& textures, VkSampleCountFlagBits samples) {
    constexpr VkDeviceSize cells = kSize * kSize;
    spectrum_ = gpu.CreateBuffer("ocean spectrum", cells * kCascadeCount * 16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false);
    fields_ = gpu.CreateBuffer("ocean fields", cells * kCascadeCount * kFields * 8, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false);
    scratch_ = gpu.CreateBuffer("ocean scratch", fields_.size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false);

    ImageDesc desc;
    desc.width = desc.height = kSize;
    desc.layers = kCascadeCount;
    desc.mips = MipCount(kSize);
    desc.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    desc.name = "ocean displacement";
    displacement_ = gpu.CreateImage(desc);
    desc.name = "ocean slope";
    slope_ = gpu.CreateImage(desc);
    textures.oceanDisplacement = displacement_.sampled;
    textures.oceanSlope = slope_.sampled;

    spectrumPipeline_ = gpu.CreateComputePipeline("ocean_spectrum.comp");
    update_ = gpu.CreateComputePipeline("ocean_update.comp");
    fft_ = gpu.CreateComputePipeline("ocean_fft.comp");
    assemble_ = gpu.CreateComputePipeline("ocean_assemble.comp");
    gpu.Immediate([&](VkCommandBuffer cmd) {
        gpu.BindGlobals(cmd);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, spectrumPipeline_);
        gpu.Push(cmd, spectrum_.address);
        vkCmdDispatch(cmd, kSize / 8, kSize / 8, kCascadeCount);
        for (GpuImage* image : {&displacement_, &slope_}) {
            Gpu::Transition(cmd, *image, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
            const VkClearColorValue zero{};
            const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
            vkCmdClearColorImage(cmd, image->handle, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &range);
        }
    });

    // Full grid for the innermost level and a frame-shaped grid for the others
    std::vector<uint32_t> full, ring;
    for (int z = 0; z < kGrid; ++z) {
        for (int x = 0; x < kGrid; ++x) {
            const uint32_t a = static_cast<uint32_t>(z * (kGrid + 1) + x), b = a + kGrid + 1;
            // The finer grid can be shifted by two cells, the overlap closes the gap on every side.
            constexpr int kLow = kGrid / 4 + 2, kHigh = kGrid * 3 / 4 - 2;
            const bool inside = x >= kLow && x < kHigh && z >= kLow && z < kHigh;
            for (const uint32_t i : {a, b, a + 1, a + 1, b, b + 1}) {
                full.push_back(i);
                if (!inside) ring.push_back(i);
            }
        }
    }
    innerIndexCount_ = static_cast<uint32_t>(full.size());
    indexCount_ = static_cast<uint32_t>(ring.size());
    innerIndices_ = gpu.CreateStaticBuffer("ocean inner indices", std::span<const uint32_t>(full), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    indices_ = gpu.CreateStaticBuffer("ocean ring indices", std::span<const uint32_t>(ring), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);

    GraphicsPipelineDesc pipeline;
    pipeline.name = "ocean";
    pipeline.vertex = "ocean.vert";
    pipeline.fragment = "ocean.frag";
    pipeline.colors = {kHdrFormat};
    pipeline.depth = kDepthFormat;
    pipeline.samples = samples;
    main_ = gpu.CreateGraphicsPipeline(pipeline);
    pipeline.samples = VK_SAMPLE_COUNT_1_BIT;
    pipeline.cull = VK_CULL_MODE_FRONT_BIT;
    environment_ = gpu.CreateGraphicsPipeline(pipeline);
}

void OceanRenderer::Shutdown(Gpu& gpu) {
    for (GpuBuffer* buffer : {&spectrum_, &fields_, &scratch_, &indices_, &innerIndices_}) gpu.DestroyBuffer(*buffer);
    gpu.DestroyImage(displacement_);
    gpu.DestroyImage(slope_);
    for (const VkPipeline pipeline : {spectrumPipeline_, update_, fft_, assemble_, main_, environment_}) gpu.DestroyPipeline(pipeline);
}

void OceanRenderer::Simulate(Gpu& gpu, VkCommandBuffer cmd, double time, double deltaTime) {
    constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    constexpr VkAccessFlags2 kWrite = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, kReadWrite = VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    const auto barrier = [&] { Gpu::MemoryBarrier(cmd, kCompute, kWrite, kCompute, kReadWrite); };

    barrier();
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, update_);
    const struct { VkDeviceAddress spectrum, fields; float time; } update{spectrum_.address, fields_.address, static_cast<float>(time)};
    gpu.Push(cmd, update);
    vkCmdDispatch(cmd, kSize / 8, kSize / 8, kCascadeCount);
    barrier();
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, fft_);
    for (int pass = 0; pass < 2; ++pass) {
        const struct { VkDeviceAddress source, target; } push{pass == 0 ? fields_.address : scratch_.address, pass == 0 ? scratch_.address : fields_.address};
        gpu.Push(cmd, push);
        vkCmdDispatch(cmd, kSize, kCascadeCount * kFields, 1);
        barrier();
    }
    Gpu::Transition(cmd, displacement_, VK_IMAGE_LAYOUT_GENERAL, kCompute, kReadWrite);
    Gpu::Transition(cmd, slope_, VK_IMAGE_LAYOUT_GENERAL, kCompute, kReadWrite);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, assemble_);
    const struct { VkDeviceAddress fields; uint32_t displacement, slope; float deltaTime; } assemble{fields_.address, displacement_.storage[0], slope_.storage[0], static_cast<float>(deltaTime)};
    gpu.Push(cmd, assemble);
    vkCmdDispatch(cmd, kSize / 8, kSize / 8, kCascadeCount);
    for (GpuImage* image : {&displacement_, &slope_}) {
        gpu.GenerateMips(cmd, *image);
        Gpu::Transition(cmd, *image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }
    ready_ = true;
}

void OceanRenderer::Draw(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view) {
    if (!ready_) return;
    struct Ring { Vec2 origin; float cell, unused; };
    const Gpu::Upload upload = gpu.AllocateArray<Ring>(kRings);
    auto* rings = static_cast<Ring*>(upload.data);
    // Fine cells are useful only close to the water.
    const double height = std::max(view.camera.y, 1.0);
    double cell = 0.5;
    while (cell * 24.0 < height * 0.5 && cell < 32.0) cell *= 2.0;
    int count = 0;
    for (; count < kRings; ++count) {
        const double snap = cell * 2.0;
        // Each ring is centered on the grid of the next coarser one so the seams coincide.
        const double cx = std::floor(view.camera.x / (snap * 2.0)) * snap * 2.0, cz = std::floor(view.camera.z / (snap * 2.0)) * snap * 2.0;
        const double half = cell * kGrid * 0.5;
        rings[count] = {{static_cast<float>(cx - half), static_cast<float>(cz - half)}, static_cast<float>(cell), 0.0f};
        if (half > 130000.0) {
            ++count;
            break;
        }
        cell *= 2.0;
    }
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, view.environment ? environment_ : main_);
    const struct { VkDeviceAddress frame, rings; } push{view.frame, upload.address};
    gpu.Push(cmd, push);
    // The finest ring is a full grid, every coarser ring leaves the middle open.
    vkCmdBindIndexBuffer(cmd, innerIndices_.handle, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(cmd, innerIndexCount_, 1, 0, 0, 0);
    vkCmdBindIndexBuffer(cmd, indices_.handle, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(cmd, indexCount_, static_cast<uint32_t>(count - 1), 0, 0, 1);
    if (view.statistics) {
        view.statistics->Add(innerIndexCount_ / 3);
        view.statistics->Add(static_cast<uint64_t>(indexCount_ / 3) * static_cast<uint64_t>(count - 1));
    }
}

}  // namespace bw
