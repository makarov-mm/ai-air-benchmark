#include "render/cloud_renderer.h"

#include "world/clouds.h"

namespace bw {
namespace {
constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
constexpr VkPipelineStageFlags2 kAnyShader = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
constexpr VkAccessFlags2 kWrite = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
constexpr VkAccessFlags2 kSampled = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
constexpr uint32_t kNoiseSize = 128, kDetailSize = 64;
}  // namespace

void CloudRenderer::Initialize(Gpu& gpu, const CloudField& field, TextureTable& textures, VkSampleCountFlagBits samples, uint32_t lightSize, uint32_t shadowSize) {
    ImageDesc desc;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    desc.format = VK_FORMAT_R8_UNORM;
    desc.name = "cloud field";
    desc.width = desc.height = CloudField::kSize;
    desc.depth = CloudField::kLayers;
    field_ = gpu.CreateImage(desc);
    gpu.UploadImage(field_, field.Voxels().data(), field.Voxels().size(), false);
    desc.name = "cloud clearance";
    desc.width = desc.height = CloudField::kSkipSize;
    desc.depth = CloudField::kSkipLayers;
    skip_ = gpu.CreateImage(desc);
    gpu.UploadImage(skip_, field.SkipDistances().data(), field.SkipDistances().size(), false);

    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
    desc.name = "cloud sunlight";
    desc.format = VK_FORMAT_R16_SFLOAT;
    desc.width = desc.height = lightSize;
    desc.depth = CloudField::kLayers;
    light_ = gpu.CreateImage(desc);
    desc.name = "cloud shadow";
    desc.format = VK_FORMAT_R8_UNORM;
    desc.width = desc.height = shadowSize;
    desc.depth = 1;
    shadow_ = gpu.CreateImage(desc);
    desc.format = VK_FORMAT_R8G8B8A8_UNORM;
    desc.name = "cloud shape noise";
    desc.width = desc.height = desc.depth = kNoiseSize;
    noise_ = gpu.CreateImage(desc);
    desc.name = "cloud detail noise";
    desc.width = desc.height = desc.depth = kDetailSize;
    detail_ = gpu.CreateImage(desc);
    textures.cloudField = field_.sampled;
    textures.cloudSkip = skip_.sampled;
    textures.cloudLight = light_.sampled;
    textures.cloudShadow = shadow_.sampled;
    textures.cloudNoise = noise_.sampled;
    textures.cloudDetail = detail_.sampled;

    const VkPipeline noise = gpu.CreateComputePipeline("cloud_noise.comp");
    gpu.Immediate([&](VkCommandBuffer cmd) {
        gpu.BindGlobals(cmd);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, noise);
        for (uint32_t set = 0; set < 2; ++set) {
            GpuImage& image = set == 0 ? noise_ : detail_;
            const uint32_t size = image.desc.width;
            Gpu::Transition(cmd, image, VK_IMAGE_LAYOUT_GENERAL, kCompute, kWrite, true);
            const struct { uint32_t size, target, set; } push{size, image.storage[0], set};
            gpu.Push(cmd, push);
            vkCmdDispatch(cmd, size / 4, size / 4, size / 4);
            Gpu::Transition(cmd, image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kAnyShader, kSampled);
        }
    });
    gpu.DestroyPipeline(noise);

    lightPipeline_ = gpu.CreateComputePipeline("cloud_light.comp");
    shadowPipeline_ = gpu.CreateComputePipeline("cloud_shadow.comp");
    march_ = gpu.CreateComputePipeline("clouds.comp");
    temporal_ = gpu.CreateComputePipeline("cloud_temporal.comp");
    GraphicsPipelineDesc composite;
    composite.name = "cloud composite";
    composite.vertex = "fullscreen.vert";
    composite.fragment = "cloud_composite.frag";
    composite.colors = {kHdrFormat};
    composite.cull = VK_CULL_MODE_NONE;
    composite.samples = samples;
    composite.blend = Blend::Premultiplied;
    composite.sampleShading = samples != VK_SAMPLE_COUNT_1_BIT;
    samples_ = samples;
    composite_ = gpu.CreateGraphicsPipeline(composite);
}

void CloudRenderer::Shutdown(Gpu& gpu) {
    for (GpuImage* image : {&field_, &skip_, &light_, &shadow_, &noise_, &detail_, &color_, &guide_, &history_[0], &history_[1], &historyGuide_[0], &historyGuide_[1]}) gpu.DestroyImage(*image);
    for (const VkPipeline pipeline : {lightPipeline_, shadowPipeline_, march_, temporal_, composite_}) gpu.DestroyPipeline(pipeline);
}

void CloudRenderer::Resize(Gpu& gpu, uint32_t width, uint32_t height) {
    ImageDesc desc;
    desc.width = (width + 1) / 2;
    desc.height = (height + 1) / 2;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
    desc.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    desc.name = "cloud color";
    gpu.RecreateImage(color_, desc);
    for (GpuImage& image : history_) gpu.RecreateImage(image, desc);
    desc.format = VK_FORMAT_R32G32_SFLOAT;
    desc.name = "cloud guide";
    gpu.RecreateImage(guide_, desc);
    for (GpuImage& image : historyGuide_) gpu.RecreateImage(image, desc);
}

void CloudRenderer::BakeLight(Gpu& gpu, VkCommandBuffer cmd, VkDeviceAddress frame) {
    Gpu::Transition(cmd, light_, VK_IMAGE_LAYOUT_GENERAL, kCompute, kWrite, true);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, lightPipeline_);
    const struct { VkDeviceAddress frame; uint32_t width, height, depth, target; } push{frame, light_.desc.width, light_.desc.height, light_.desc.depth, light_.storage[0]};
    gpu.Push(cmd, push);
    vkCmdDispatch(cmd, (light_.desc.width + 7) / 8, (light_.desc.height + 7) / 8, light_.desc.depth);
    Gpu::Transition(cmd, light_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kAnyShader, kSampled);

    Gpu::Transition(cmd, shadow_, VK_IMAGE_LAYOUT_GENERAL, kCompute, kWrite, true);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, shadowPipeline_);
    const struct { VkDeviceAddress frame; uint32_t size, target; } shadow{frame, shadow_.desc.width, shadow_.storage[0]};
    gpu.Push(cmd, shadow);
    vkCmdDispatch(cmd, (shadow_.desc.width + 7) / 8, (shadow_.desc.height + 7) / 8, 1);
    Gpu::Transition(cmd, shadow_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kAnyShader, kSampled);
}

void CloudRenderer::March(Gpu& gpu, VkCommandBuffer cmd, VkDeviceAddress frame, uint32_t depth) {
    const size_t previous = current_;
    current_ ^= 1;
    const uint32_t width = color_.desc.width, height = color_.desc.height;
    Gpu::Transition(cmd, color_, VK_IMAGE_LAYOUT_GENERAL, kCompute, kWrite, true);
    Gpu::Transition(cmd, guide_, VK_IMAGE_LAYOUT_GENERAL, kCompute, kWrite, true);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, march_);
    const struct { VkDeviceAddress frame; uint32_t width, height, color, guide, depth; } march{frame, width, height, color_.storage[0], guide_.storage[0], depth};
    gpu.Push(cmd, march);
    vkCmdDispatch(cmd, (width + 7) / 8, (height + 7) / 8, 1);
    Gpu::Transition(cmd, color_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kCompute, kSampled);
    Gpu::Transition(cmd, guide_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kCompute | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, kSampled);

    for (GpuImage* image : {&history_[previous], &historyGuide_[previous]}) {
        if (image->layout == VK_IMAGE_LAYOUT_UNDEFINED) Gpu::Transition(cmd, *image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kCompute, kSampled, true);
    }
    Gpu::Transition(cmd, history_[current_], VK_IMAGE_LAYOUT_GENERAL, kCompute, kWrite, true);
    Gpu::Transition(cmd, historyGuide_[current_], VK_IMAGE_LAYOUT_GENERAL, kCompute, kWrite, true);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, temporal_);
    const struct { VkDeviceAddress frame; uint32_t width, height, current, guide, history, historyGuide, outColor, outGuide; } filter{
        frame, width, height, color_.sampled, guide_.sampled, history_[previous].sampled, historyGuide_[previous].sampled, history_[current_].storage[0], historyGuide_[current_].storage[0]};
    gpu.Push(cmd, filter);
    vkCmdDispatch(cmd, (width + 7) / 8, (height + 7) / 8, 1);
    Gpu::Transition(cmd, history_[current_], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kAnyShader, kSampled);
    Gpu::Transition(cmd, historyGuide_[current_], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kAnyShader, kSampled);
}

void CloudRenderer::Composite(Gpu& gpu, VkCommandBuffer cmd, VkDeviceAddress frame, uint32_t sceneDepth) const {
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, composite_);
    const struct { VkDeviceAddress frame; uint32_t clouds, guide, depth; int32_t samples; } push{frame, history_[current_].sampled, historyGuide_[current_].sampled, sceneDepth, static_cast<int32_t>(samples_)};
    gpu.Push(cmd, push);
    vkCmdDraw(cmd, 3, 1, 0, 0);
}

}  // namespace bw
