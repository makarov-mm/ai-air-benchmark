#include "render/environment_probe.h"

#include <cstring>

namespace bw {
namespace {
constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
constexpr VkAccessFlags2 kSampled = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
constexpr VkAccessFlags2 kWrite = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;

struct FaceBasis { Vec3 right, up, forward; };
// Cube faces are left-handed images, therefore the environment pipelines cull the opposite winding.
constexpr FaceBasis kFaces[6] = {{{0, 0, -1}, {0, 1, 0}, {1, 0, 0}},  {{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}}, {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}},
                                 {{1, 0, 0}, {0, 0, 1}, {0, -1, 0}}, {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},  {{-1, 0, 0}, {0, 1, 0}, {0, 0, -1}}};
}  // namespace

void SetFrameView(FrameData& f, const Vec3d& camera, const Vec3& right, const Vec3& up, const Vec3& forward, float tanHalfWidth, float tanHalfHeight, float nearPlane,
                  uint32_t width, uint32_t height) {
    f.camera = Vec3(camera);
    f.cameraRight = right;
    f.cameraUp = up;
    f.cameraForward = forward;
    f.tanHalfWidth = tanHalfWidth;
    f.tanHalfHeight = tanHalfHeight;
    f.nearPlane = nearPlane;
    f.viewport = {static_cast<float>(width), static_cast<float>(height)};
    f.inverseViewport = {1.0f / f.viewport.x, 1.0f / f.viewport.y};
    // Rows: x = right / tan, y = -up / tan, z = near plane, w = distance along the view axis
    const Vec3 x = right / tanHalfWidth, y = up / -tanHalfHeight;
    f.viewProjection.c[0] = {x.x, y.x, 0.0f, forward.x};
    f.viewProjection.c[1] = {x.y, y.y, 0.0f, forward.y};
    f.viewProjection.c[2] = {x.z, y.z, 0.0f, forward.z};
    f.viewProjection.c[3] = {0.0f, 0.0f, nearPlane, 0.0f};
    f.inverseViewProjection = Inverse(f.viewProjection);
}

void EnvironmentProbe::Initialize(Gpu& gpu, TextureTable& textures, uint32_t size) {
    size_ = size;
    ImageDesc desc;
    desc.width = desc.height = size;
    desc.name = "environment color";
    desc.format = kHdrFormat;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    color_ = gpu.CreateImage(desc);
    desc.name = "environment depth";
    desc.format = kDepthFormat;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    depth_ = gpu.CreateImage(desc);
    desc.name = "environment cube";
    desc.format = kHdrFormat;
    desc.layers = 6;
    desc.cube = true;
    desc.mips = kMips;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    raw_ = gpu.CreateImage(desc);
    desc.name = "filtered environment cube";
    desc.general = true;
    filtered_ = gpu.CreateImage(desc);
    textures.environment = filtered_.sampled;
    gpu.Immediate([&](VkCommandBuffer cmd) {
        // A neutral sky color until the first update finishes
        const VkClearColorValue gray{{0.5f, 0.6f, 0.8f, 1.0f}};
        for (GpuImage* image : {&raw_, &filtered_}) {
            Gpu::Transition(cmd, *image, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
            const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
            vkCmdClearColorImage(cmd, image->handle, VK_IMAGE_LAYOUT_GENERAL, &gray, 1, &range);
        }
    });
    resolve_ = gpu.CreateComputePipeline("environment_resolve.comp");
    filter_ = gpu.CreateComputePipeline("environment_filter.comp");
}

void EnvironmentProbe::Shutdown(Gpu& gpu) {
    for (GpuImage* image : {&color_, &depth_, &raw_, &filtered_}) gpu.DestroyImage(*image);
    gpu.DestroyPipeline(resolve_);
    gpu.DestroyPipeline(filter_);
}

void EnvironmentProbe::Update(Gpu& gpu, VkCommandBuffer cmd, const FrameData& base, const Vec3d& center, uint32_t face, const DrawScene& draw) {
    const FaceBasis& basis = kFaces[face];
    const Gpu::Upload upload = gpu.Allocate(sizeof(FrameData));
    FrameData f = base;
    SetFrameView(f, center, basis.right, basis.up, basis.forward, 1.0f, 1.0f, 0.5f, size_, size_);
    f.simple = 1;
    f.lightCount = 0;
    std::memcpy(upload.data, &f, sizeof(f));

    Gpu::Transition(cmd, color_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT, true);
    Gpu::Transition(cmd, depth_, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT, true);
    BeginPass(cmd, {color_.view, VK_ATTACHMENT_LOAD_OP_DONT_CARE, depth_.view, VK_ATTACHMENT_LOAD_OP_CLEAR, size_, size_});
    RenderView view;
    view.frame = upload.address;
    view.data = static_cast<const FrameData*>(upload.data);
    view.camera = center;
    view.frustum = Frustum::Perspective(basis.right, basis.up, basis.forward, 1.0f, 1.0f);
    view.environment = true;
    view.detail = 0.32f;
    draw(cmd, view);
    EndPass(cmd);

    Gpu::Transition(cmd, color_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kCompute, kSampled);
    Gpu::Transition(cmd, depth_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kCompute, kSampled);
    Gpu::Transition(cmd, raw_, VK_IMAGE_LAYOUT_GENERAL, kCompute, kWrite);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, resolve_);
    const struct { VkDeviceAddress frame; uint32_t size, color, depth, target, face; } push{upload.address, size_, color_.sampled, depth_.sampled, raw_.storage[0], face};
    gpu.Push(cmd, push);
    vkCmdDispatch(cmd, (size_ + 7) / 8, (size_ + 7) / 8, 1);
    gpu.GenerateMips(cmd, raw_);
    Gpu::Transition(cmd, raw_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kCompute, kSampled);
    Filter(gpu, cmd, face);
}

void EnvironmentProbe::Filter(Gpu& gpu, VkCommandBuffer cmd, uint32_t face) {
    Gpu::Transition(cmd, filtered_, VK_IMAGE_LAYOUT_GENERAL, kCompute, kWrite);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, filter_);
    for (uint32_t mip = 0; mip < kMips; ++mip) {
        const uint32_t size = std::max(size_ >> mip, 1u);
        const struct { uint32_t size, source, target, face; float roughness; uint32_t diffuse; float sourceSize; } push{
            size, raw_.sampled, filtered_.storage[mip], face, static_cast<float>(mip) / 5.0f, mip == kMips - 1 ? 1u : 0u, static_cast<float>(size_)};
        gpu.Push(cmd, push);
        vkCmdDispatch(cmd, (size + 3) / 4, (size + 3) / 4, 1);
    }
    Gpu::Transition(cmd, filtered_, VK_IMAGE_LAYOUT_GENERAL,
                    kCompute | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, kSampled);
}

void EnvironmentProbe::FilterAll(Gpu& gpu, VkCommandBuffer cmd) {
    for (uint32_t face = 0; face < 6; ++face) Filter(gpu, cmd, face);
}

}  // namespace bw
