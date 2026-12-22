// Camera description handed to every render pass.
#pragma once

#include <array>

#include "core/math.h"
#include "render/frame_data.h"
#include "render/gpu.h"

namespace bw {

/// Convex view volume in camera-relative space.
struct Frustum {
    struct Plane { Vec3 normal; float offset{}; };
    std::array<Plane, 6> planes{};
    int count{};

    static Frustum Perspective(const Vec3& right, const Vec3& up, const Vec3& forward, float tanX, float tanY) {
        Frustum f;
        f.planes[0] = {Normalize(forward * tanX + right), 0.0f};
        f.planes[1] = {Normalize(forward * tanX - right), 0.0f};
        f.planes[2] = {Normalize(forward * tanY + up), 0.0f};
        f.planes[3] = {Normalize(forward * tanY - up), 0.0f};
        f.planes[4] = {forward, 0.0f};
        f.count = 5;
        return f;
    }
    /// Box used by a shadow cascade. The side facing the sun stays open so that distant casters are kept.
    static Frustum Box(const Vec3& center, const Vec3& right, const Vec3& up, const Vec3& forward, float half, float depth) {
        Frustum f;
        f.planes[0] = {right, half - Dot(right, center)};
        f.planes[1] = {-right, half + Dot(right, center)};
        f.planes[2] = {up, half - Dot(up, center)};
        f.planes[3] = {-up, half + Dot(up, center)};
        f.planes[4] = {-forward, depth + Dot(forward, center)};
        f.count = 5;
        return f;
    }
    bool Sphere(const Vec3& center, float radius) const {
        for (int i = 0; i < count; ++i) {
            if (Dot(planes[static_cast<size_t>(i)].normal, center) + planes[static_cast<size_t>(i)].offset < -radius) return false;
        }
        return true;
    }
    bool Box(const Vec3& lo, const Vec3& hi) const {
        for (int i = 0; i < count; ++i) {
            const Plane& p = planes[static_cast<size_t>(i)];
            const Vec3 corner{p.normal.x > 0 ? hi.x : lo.x, p.normal.y > 0 ? hi.y : lo.y, p.normal.z > 0 ? hi.z : lo.z};
            if (Dot(p.normal, corner) + p.offset < 0.0f) return false;
        }
        return true;
    }
};

struct RenderStatistics {
    uint64_t triangles{};
    uint32_t drawCalls{};
    void Add(uint64_t triangleCount) {
        triangles += triangleCount;
        ++drawCalls;
    }
};

struct RenderView {
    VkDeviceAddress frame{};
    const FrameData* data{};
    Vec3d camera;
    Frustum frustum;
    bool environment{};          ///< Rendering a face of the reflection cube
    bool shadow{};
    int cascade{};
    float detail{1.0f};          ///< Larger values keep fine geometry at greater distances
    RenderStatistics* statistics{};
};

inline constexpr VkFormat kHdrFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
inline constexpr VkFormat kDepthFormat = VK_FORMAT_D32_SFLOAT;

/// Records a dynamic rendering pass for one color and one depth target.
struct PassTargets {
    VkImageView color{};
    VkAttachmentLoadOp colorLoad{VK_ATTACHMENT_LOAD_OP_LOAD};
    VkImageView depth{};
    VkAttachmentLoadOp depthLoad{VK_ATTACHMENT_LOAD_OP_LOAD};
    uint32_t width{}, height{};
};
void BeginPass(VkCommandBuffer cmd, const PassTargets& targets);
void EndPass(VkCommandBuffer cmd);

}  // namespace bw
