// BREAKWATER - renderer internals shared by the renderer source files.
#pragma once

#include "render/renderer.h"

namespace bw {

constexpr uint32_t kMaxTerrainNodes = 4096;
constexpr uint32_t kMaxTracers = 2048;
constexpr uint32_t kMaxDecalVertices = 6 * 640;
constexpr uint32_t kMaxUiVertices = 120000;
constexpr int kGpuMarks = 8;
constexpr uint32_t kEnvSize = 128;
constexpr uint32_t kShadowAlloc = 2048; // allocated size of each shadow cascade; lower quality uses a corner of it
constexpr uint32_t kEnvMips = 6;
constexpr uint32_t kMaxEnvNodes = 640;
constexpr float kEnvLodRange = 150.0f;

VkRenderingAttachmentInfo colorAttachment(VkImageView view, VkAttachmentLoadOp load, VkAttachmentStoreOp store, float r, float g, float b, float a,
                                          VkImageLayout layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
VkRenderingAttachmentInfo depthAttachment(VkImageView view, VkAttachmentLoadOp load, VkAttachmentStoreOp store, float clearDepth,
                                          VkImageLayout layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);

struct Renderer::FrameContext {
    FrameResources* fr = nullptr;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    int slot = 0;
    size_t uboCursor = 0, uboEnd = 0;
    uint32_t swapIndex = 0;
    FrameUbo ubo;
    uint32_t uboMain = 0;
    float aspect = 1.0f, fovY = 1.0f, nearZ = 0.3f, time = 0.0f, simTime = 0.0f;
    Vec3 camPos, camFwd, camUp, camRight;
    Mat4 viewProj;
    Frustum frustum;
    Mat4 cascadeMat[4];
    float cascadeRadius[4] = {0, 0, 0, 0};
    float cascadeFar[4] = {0, 0, 0, 0};
    Vec3 cascadeCenter[4];
    uint32_t terrainNodeCount = 0;
    uint32_t envNodeFirst = 0, envNodeCount = 0;

    struct AircraftDraw {
        int type = 0;
        uint32_t uboOffset = 0;
        Vec3 rel;                // position relative to the camera
        float radius = 8.0f;
        uint32_t firstIndex = 0, indexCount = 0;   // opaque geometry of the chosen level of detail
        uint32_t shadowFirst = 0, shadowCount = 0; // geometry used in the shadow maps
        uint32_t glassFirst = 0, glassCount = 0;
        uint32_t diskFirst = 0, diskCount = 0;
        float distance = 0.0f;
    };
    std::vector<AircraftDraw> aircraft;

    struct TreeDraw {
        uint32_t firstInstance = 0, count = 0;
        int lod = 0;
        int type = 0;
        bool visible = true;
        Vec3 rel;
        float radius = 0.0f;
    };
    std::vector<TreeDraw> trees;
    uint32_t particleCount = 0, tracerCount = 0, decalVertexCount = 0;
    const Sim* sim = nullptr;
    float alpha = 1.0f;
};

} // namespace bw
