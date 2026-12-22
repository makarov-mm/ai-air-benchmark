#include "render/atmosphere.h"

#include "world/geography.h"

namespace bw {

void Atmosphere::Initialize(Gpu& gpu, TextureTable& textures, VkSampleCountFlagBits samples) {
    ImageDesc desc;
    desc.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
    desc.name = "transmittance";
    desc.width = 256;
    desc.height = 64;
    transmittance_ = gpu.CreateImage(desc);
    desc.name = "multiple scattering";
    desc.width = desc.height = 32;
    multiScatter_ = gpu.CreateImage(desc);
    desc.name = "sky view";
    desc.width = 256;
    desc.height = 160;
    skyView_ = gpu.CreateImage(desc);
    textures.transmittance = transmittance_.sampled;
    textures.multiScatter = multiScatter_.sampled;
    textures.skyView = skyView_.sampled;

    const VkPipeline transmittance = gpu.CreateComputePipeline("sky_transmittance.comp");
    const VkPipeline multiple = gpu.CreateComputePipeline("sky_multiscatter.comp");
    skyViewPipeline_ = gpu.CreateComputePipeline("sky_view.comp");
    constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    gpu.Immediate([&](VkCommandBuffer cmd) {
        gpu.BindGlobals(cmd);
        struct Push { uint32_t width, height, target, transmittance; };
        Gpu::Transition(cmd, transmittance_, VK_IMAGE_LAYOUT_GENERAL, kCompute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, true);
        Gpu::Transition(cmd, multiScatter_, VK_IMAGE_LAYOUT_GENERAL, kCompute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, true);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, transmittance);
        gpu.Push(cmd, Push{256, 64, transmittance_.storage[0], 0});
        vkCmdDispatch(cmd, 32, 8, 1);
        Gpu::Transition(cmd, transmittance_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, multiple);
        gpu.Push(cmd, Push{32, 32, multiScatter_.storage[0], transmittance_.sampled});
        vkCmdDispatch(cmd, 8, 8, 1);
        Gpu::Transition(cmd, multiScatter_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    });
    gpu.DestroyPipeline(transmittance);
    gpu.DestroyPipeline(multiple);

    GraphicsPipelineDesc pipeline;
    pipeline.name = "sky";
    pipeline.vertex = "fullscreen.vert";
    pipeline.fragment = "sky.frag";
    pipeline.colors = {kHdrFormat};
    pipeline.depth = kDepthFormat;
    pipeline.depthWrite = false;
    pipeline.cull = VK_CULL_MODE_NONE;
    pipeline.samples = samples;
    main_ = gpu.CreateGraphicsPipeline(pipeline);
    pipeline.samples = VK_SAMPLE_COUNT_1_BIT;
    environment_ = gpu.CreateGraphicsPipeline(pipeline);
}

void Atmosphere::Shutdown(Gpu& gpu) {
    for (GpuImage* image : {&transmittance_, &multiScatter_, &skyView_}) gpu.DestroyImage(*image);
    for (const VkPipeline pipeline : {skyViewPipeline_, main_, environment_}) gpu.DestroyPipeline(pipeline);
}

void Atmosphere::Update(Gpu& gpu, VkCommandBuffer cmd, VkDeviceAddress frame) {
    constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    Gpu::Transition(cmd, skyView_, VK_IMAGE_LAYOUT_GENERAL, kCompute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, true);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, skyViewPipeline_);
    const struct { VkDeviceAddress frame; uint32_t width, height, target; } push{frame, skyView_.desc.width, skyView_.desc.height, skyView_.storage[0]};
    gpu.Push(cmd, push);
    vkCmdDispatch(cmd, (skyView_.desc.width + 7) / 8, (skyView_.desc.height + 7) / 8, 1);
    Gpu::Transition(cmd, skyView_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    kCompute | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
}

void Atmosphere::Draw(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view) {
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, view.environment ? environment_ : main_);
    gpu.Push(cmd, view.frame);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    if (view.statistics) view.statistics->Add(1);
}

Vec3 Atmosphere::SunColor() {
    // Numeric integral of the medium in shaders/atmosphere.glsl along the sun direction
    constexpr double kGround = 6360.0, kTop = 6420.0;
    const double mu = std::sin(geo::kSunElevation), r = kGround + 0.05;
    const double distance = -r * mu + std::sqrt(r * r * (mu * mu - 1.0) + kTop * kTop);
    Vec3d depth;
    constexpr int kSteps = 256;
    for (int i = 0; i < kSteps; ++i) {
        const double t = (i + 0.5) / kSteps * distance;
        const double altitude = std::sqrt(r * r + t * t + 2.0 * r * mu * t) - kGround;
        const double rayleigh = std::exp(-altitude / 8.0), mie = std::exp(-altitude / 1.15) * 14.4e-3;
        const double ozone = std::max(0.0, 1.0 - std::abs(altitude - 25.0) / 15.0);
        depth += (Vec3d{5.802e-3, 13.558e-3, 33.1e-3} * rayleigh + Vec3d{mie, mie, mie} + Vec3d{0.650e-3, 1.881e-3, 0.085e-3} * ozone) * (distance / kSteps);
    }
    return Vec3{static_cast<float>(std::exp(-depth.x)), static_cast<float>(std::exp(-depth.y)), static_cast<float>(std::exp(-depth.z))} * kSunIntensity;
}

}  // namespace bw
