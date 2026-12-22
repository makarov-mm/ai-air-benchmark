#include "render/shadow_maps.h"

#include "world/geography.h"

namespace bw {

void ShadowMaps::Initialize(Gpu& gpu, TextureTable& textures, uint32_t size) {
    size_ = size;
    ImageDesc desc;
    desc.name = "shadow cascades";
    desc.width = desc.height = size;
    desc.layers = kCascades;
    desc.format = kDepthFormat;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    map_ = gpu.CreateImage(desc);
    textures.shadowMap = map_.sampled;
    forward_ = -Vec3(geo::SunDirection());
    right_ = Normalize(Cross(forward_, Vec3{0, 1, 0}));
    up_ = Cross(right_, forward_);
}

void ShadowMaps::Place(FrameData& f, const Vec3d& camera, const Vec3& forward, const Vec3d& focus, bool reset) {
    // Half extents grow by about five times per cascade. Casters toward the sun are kept by the depth range.
    constexpr float kHalf[kCascades] = {8.4f, 52.0f, 280.0f, 1500.0f};
    constexpr float kDepth[kCascades] = {40.0f, 160.0f, 520.0f, 2000.0f};
    ++frame_;
    const Vec3 level = Normalize(Vec3{forward.x, 0.0f, forward.z}, forward);
    for (int i = 0; i < kCascades; ++i) {
        Cascade& c = cascades_[static_cast<size_t>(i)];
        // Distant cascades change slowly and are refreshed in turn.
        c.due = reset || i < 2 || (i == 2 ? frame_ % 2 == 0 : frame_ % 4 == 1);
        const float texel = 2.0f * kHalf[i] / static_cast<float>(size_);
        if (c.due) {
            c.half = kHalf[i];
            c.depth = kDepth[i];
            Vec3d wanted = focus;
            if (i == 1) wanted = camera + Vec3d(level) * (kHalf[i] * 0.55) - Vec3d{0, std::min(camera.y - focus.y, 10.0), 0};
            if (i > 1) wanted = camera + Vec3d(level) * (kHalf[i] * 0.70);
            // Snapping to whole texels keeps edges still while the camera moves.
            const Vec3d r(right_), u(up_), d(forward_);
            const double x = std::floor(Dot(wanted, r) / texel) * texel, y = std::floor(Dot(wanted, u) / texel) * texel;
            c.center = r * x + u * y + d * Dot(wanted, d);
        }
        const Vec3 offset(camera - c.center);
        const Vec3 x = right_ / c.half, y = up_ / -c.half, z = forward_ / (-2.0f * c.depth);
        Mat4& m = f.shadowMatrix[i];
        m.c[0] = {x.x, y.x, z.x, 0.0f};
        m.c[1] = {x.y, y.y, z.y, 0.0f};
        m.c[2] = {x.z, y.z, z.z, 0.0f};
        m.c[3] = {Dot(x, offset), Dot(y, offset), Dot(z, offset) + 0.5f, 1.0f};
        (&f.cascadeRange.x)[i] = 2.0f * c.half;
        (&f.cascadeTexel.x)[i] = texel;
    }
}

void ShadowMaps::Render(VkCommandBuffer cmd, const RenderView& base, const DrawCasters& draw) {
    constexpr VkPipelineStageFlags2 kDepthStages = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    Gpu::Transition(cmd, map_, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, kDepthStages,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
    for (int i = 0; i < kCascades; ++i) {
        const Cascade& c = cascades_[static_cast<size_t>(i)];
        if (!c.due) continue;
        BeginPass(cmd, {{}, VK_ATTACHMENT_LOAD_OP_DONT_CARE, map_.layerViews[static_cast<size_t>(i)], VK_ATTACHMENT_LOAD_OP_CLEAR, size_, size_});
        vkCmdSetDepthBias(cmd, -1.5f, 0.0f, -2.0f);
        RenderView view = base;
        view.shadow = true;
        view.cascade = i;
        view.frustum = Frustum::Box(Vec3(c.center - base.camera), right_, up_, forward_, c.half, c.depth);
        draw(cmd, view);
        EndPass(cmd);
    }
    Gpu::Transition(cmd, map_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
}

}  // namespace bw
