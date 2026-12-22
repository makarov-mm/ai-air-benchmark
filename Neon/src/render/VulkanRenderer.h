#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define VK_USE_PLATFORM_WIN32_KHR
#include <vulkan/vulkan.h>
#include <windows.h>

#include "../core/Math.h"
#include "../core/Mission.h"
#include "../assets/MeshGen.h"
#include "../assets/TextureGen.h"
#include "../assets/FontGen.h"
#include "HudRenderer.h"

#include <vector>
#include <array>
#include <string>
#include <cstdint>

namespace bw {

constexpr uint32_t kFramesInFlight = 2;
constexpr uint32_t kMaxFlashLightsUBO = 8;
constexpr uint32_t kMaxCloudCellsUBO = 48;

struct alignas(16) GlobalUBOData {
    Mat4 viewProj;
    Mat4 invViewProj;
    Mat4 prevViewProj;
    Mat4 view;
    Mat4 proj;
    Vec4 cameraPosTime;
    Vec4 sunDirIntensity;
    Vec4 sunColorExposure;
    Vec4 skyHorizonColor;
    Vec4 skyZenithColor;
    Vec4 windAndScreen;
    Vec4 qualityParams;
    Mat4 cascadeViewProj[4];
    Vec4 cascadeSplits;
    Vec4 flashPosRad[kMaxFlashLightsUBO];
    Vec4 flashColInt[kMaxFlashLightsUBO];
    Vec4 cloudCells[kMaxCloudCellsUBO];
    Vec4 cloudCellHeights[kMaxCloudCellsUBO];
    int32_t counts[4];
    Vec4 playerShadowInfo;
};

struct MeshPushConstants {
    Mat4 model;
    Vec4 tintAndFlags;
    Vec4 extraParams;
};

struct GpuBuffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
    void* mapped = nullptr;
};

struct GpuImage {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t mipLevels = 1;
    uint32_t layers = 1;
};

struct GpuMesh {
    GpuBuffer vb;
    GpuBuffer ib;
    uint32_t indexCount = 0;
    uint32_t vertexCount = 0;
    Vec3 boundsMin{0.0f};
    Vec3 boundsMax{0.0f};
};

struct GpuMaterial {
    GpuImage albedo;
    GpuImage normal;
    GpuImage orm;
    VkDescriptorSet descSet = VK_NULL_HANDLE;
};

struct GpuAircraftModel {
    std::array<GpuMesh, static_cast<size_t>(PartMeshId::Count)> parts;
    std::array<Vec3, static_cast<size_t>(PartMeshId::Count)> pivots;
    std::array<bool, static_cast<size_t>(PartMeshId::Count)> hasPart{};
    GpuMesh lod1;
};

struct GpuTerrainChunk {
    GpuMesh mesh;
    Vec3 boundsMin{0.0f};
    Vec3 boundsMax{0.0f};
};

class VulkanRenderer {
public:
    VulkanRenderer() = default;
    ~VulkanRenderer();

    bool Initialize(HWND hwnd, int width, int height, const std::string& shaderDir,
                    const World& world, bool uncappedPresent, RenderQualitySettings quality);
    void Shutdown();

    void OnResize(int width, int height);
    void SetQuality(const RenderQualitySettings& quality);
    void NotifySceneReset();

    // Render complete frame; optionally capture full-resolution RGBA8 pixels for --captures
    bool RenderFrame(const GameSimulation& sim, const HudOverlayState& ui,
                     FramePerfStats& ioPerf, std::vector<uint8_t>* outCaptureBGRA = nullptr,
                     int* outCaptureW = nullptr, int* outCaptureH = nullptr);

    const std::string& DeviceName() const noexcept { return m_deviceName; }
    const std::string& DriverInfo() const noexcept { return m_driverVersionStr; }
    const char* PresentModeName() const noexcept { return m_presentModeName; }
    int SwapchainWidth() const noexcept { return static_cast<int>(m_swapExtent.width); }
    int SwapchainHeight() const noexcept { return static_cast<int>(m_swapExtent.height); }
    const std::string& LastError() const noexcept { return m_lastError; }
    uint32_t ValidationErrorCount() const noexcept { return m_validationErrors; }

private:
    // Context & Setup (VulkanContext.cpp)
    bool CreateInstance();
    bool CreateSurface(HWND hwnd);
    bool PickPhysicalDevice();
    bool CreateLogicalDevice();
    bool CreateCommandAndSyncObjects();
    bool CreateSamplers();
    bool CreateDescriptorLayoutsAndPool();
    bool CreateSwapchain(int reqW, int reqH);
    void DestroySwapchainAndScreenTargets();
    bool CreateShadowResources();
    void DestroyShadowResources();
    bool CreateCubemapResources();
    bool CreateScreenTargets();
    bool CreateRenderPasses();
    bool CreatePipelines();
    bool RecreateSwapchain(int reqW, int reqH);

    // Helpers
    uint32_t FindMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags props) const;
    bool CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props, GpuBuffer& out, bool map = false);
    void DestroyBuffer(GpuBuffer& b);
    bool CreateImage(uint32_t w, uint32_t h, uint32_t depth, uint32_t mips, uint32_t layers,
                     VkFormat fmt, VkImageTiling tiling, VkImageUsageFlags usage, VkImageCreateFlags flags,
                     VkImageViewType viewType, VkImageAspectFlags aspect, GpuImage& out);
    void DestroyImage(GpuImage& img);
    VkCommandBuffer BeginSingleTimeCommands();
    void EndSingleTimeCommands(VkCommandBuffer cmd);
    void TransitionImageLayout(VkCommandBuffer cmd, VkImage img, VkImageAspectFlags aspect,
                               VkImageLayout oldL, VkImageLayout newL,
                               uint32_t baseMip = 0, uint32_t mipCount = 1,
                               uint32_t baseLayer = 0, uint32_t layerCount = 1);
    bool UploadMesh(const MeshData& mesh, GpuMesh& out);
    bool UploadTexture2D(const Texture2DData& tex, bool generateMips, GpuImage& out);
    bool UploadTexture3D(const Texture3DData& vol, GpuImage& out);
    bool UploadMaterial(const MaterialTextureSet& set, GpuMaterial& out);
    VkShaderModule LoadShaderModule(const std::string& filename);

    // Scene & Frame Rendering (VulkanRenderer.cpp)
    bool UploadWorldAndAssets(const World& world);
    void UpdateGlobalDescriptorSets();
    void UpdateScreenDescriptorSets();
    void ComputeShadowCascades(const CameraController& cam, float aspect, GlobalUBOData& ubo);
    void FillCommonUBO(const GameSimulation& sim, const HudOverlayState& ui, GlobalUBOData& ubo, uint32_t frameIdx);
    void RenderCubemapFace(VkCommandBuffer cmd, int faceIdx, const GameSimulation& sim, const HudOverlayState& ui);
    void GenerateCubemapMipmaps(VkCommandBuffer cmd);
    void DrawAircraft(VkCommandBuffer cmd, const Aircraft& ac, float alpha, const Vec3& camPos,
                      bool shadowPass, bool transparentPass, const Mat4* shadowVP,
                      uint32_t& ioDraws, uint32_t& ioTris);
    void DrawWorldSceneOpaque(VkCommandBuffer cmd, const GameSimulation& sim, const Frustum& frustum,
                              const Vec3& camPos, bool excludePlayer, bool shadowPass, const Mat4* shadowVP,
                              uint32_t& ioDraws, uint32_t& ioTris);
    void BuildDynamicTransparentBatch(const GameSimulation& sim, const Vec3& camPos, uint32_t frameIdx);
    void ReadbackSwapchainImage(uint32_t imageIndex, std::vector<uint8_t>& outBGRA, int& outW, int& outH);

    // Core handles
    HWND m_hwnd = nullptr;
    std::string m_shaderDir;
    std::string m_lastError;
    std::string m_deviceName = "Unknown GPU";
    std::string m_driverVersionStr = "Unknown";
    const char* m_presentModeName = "FIFO";
    bool m_uncappedPresent = false;
    bool m_validationEnabled = false;
    uint32_t m_validationErrors = 0;

    VkInstance m_instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT m_debugMessenger = VK_NULL_HANDLE;
    VkSurfaceKHR m_surface = VK_NULL_HANDLE;
    VkPhysicalDevice m_physDevice = VK_NULL_HANDLE;
    VkDevice m_device = VK_NULL_HANDLE;
    uint32_t m_gfxQueueFamily = 0;
    uint32_t m_presentQueueFamily = 0;
    VkQueue m_gfxQueue = VK_NULL_HANDLE;
    VkQueue m_presentQueue = VK_NULL_HANDLE;
    float m_timestampPeriodNs = 0.0f;
    bool m_timestampsSupported = false;
    float m_maxAnisotropy = 8.0f;

    // Swapchain
    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    VkFormat m_swapFormat = VK_FORMAT_B8G8R8A8_UNORM;
    VkExtent2D m_swapExtent{1280, 720};
    std::vector<VkImage> m_swapImages;
    std::vector<VkImageView> m_swapViews;
    std::vector<VkSemaphore> m_swapRenderDoneSems;
    std::vector<VkFramebuffer> m_finalFBs;
    bool m_needResize = false;
    int m_pendingWidth = 1280;
    int m_pendingHeight = 720;

    // Quality & temporal state
    RenderQualitySettings m_quality{};
    uint32_t m_shadowRes = 2048;
    bool m_needShadowRecreate = false;
    bool m_needFullCubemapRefresh = true;
    int m_nextCubemapFace = 0;
    bool m_historyResetPending = true;
    int m_cloudPingPong = 0;
    uint32_t m_frameCounter = 0;
    Mat4 m_prevViewProj = Mat4::Identity();
    float m_adaptedExposure = 1.02f;

    // Command pools & per-frame sync
    VkCommandPool m_uploadCmdPool = VK_NULL_HANDLE;
    struct FrameResources {
        VkCommandPool cmdPool = VK_NULL_HANDLE;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkSemaphore imgAvailSem = VK_NULL_HANDLE;
        VkSemaphore renderDoneSem = VK_NULL_HANDLE;
        VkFence inFlightFence = VK_NULL_HANDLE;
        VkQueryPool queryPool = VK_NULL_HANDLE;
        bool queryValid = false;
        GpuBuffer globalUBO;
        GpuBuffer dynTransVB;
        GpuBuffer dynHudVB;
        VkDescriptorSet globalDescSet = VK_NULL_HANDLE;
    };
    std::array<FrameResources, kFramesInFlight> m_frames{};
    uint32_t m_currentFrame = 0;

    // Samplers
    VkSampler m_samplerLinearRepeat = VK_NULL_HANDLE;
    VkSampler m_samplerLinearClamp = VK_NULL_HANDLE;
    VkSampler m_samplerShadow = VK_NULL_HANDLE;
    VkSampler m_samplerCube = VK_NULL_HANDLE;
    VkSampler m_samplerNearestClamp = VK_NULL_HANDLE;

    // Descriptor layouts & pool
    VkDescriptorPool m_descPool = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_globalSetLayout = VK_NULL_HANDLE;   // Set 0 (3D passes)
    VkDescriptorSetLayout m_materialSetLayout = VK_NULL_HANDLE; // Set 1 (3-tex material / cloud / post)
    VkDescriptorSetLayout m_postSetLayout = VK_NULL_HANDLE;     // Set 1 (4-tex post compose)
    VkDescriptorSetLayout m_singleTexSetLayout = VK_NULL_HANDLE;// Set 1 / Set 0 (1-tex HUD / blur / trans)

    // Render targets
    GpuImage m_shadowImg;
    std::array<VkImageView, 4> m_shadowLayerViews{};
    std::array<VkFramebuffer, 4> m_shadowFBs{};

    static constexpr uint32_t kCubeSize = 128;
    static constexpr uint32_t kCubeMips = 5;
    GpuImage m_envCubeImg;
    GpuImage m_envCubeDepth;
    std::array<VkImageView, 6> m_envFaceViews{};
    std::array<VkFramebuffer, 6> m_envFaceFBs{};
    std::array<GpuBuffer, 6> m_cubeUBOs{};
    std::array<VkDescriptorSet, 6> m_cubeGlobalDescSets{};

    GpuImage m_hdrColor;
    GpuImage m_sceneDepth;
    VkFramebuffer m_hdrOpaqueFB = VK_NULL_HANDLE;
    VkFramebuffer m_hdrTransFB = VK_NULL_HANDLE;

    uint32_t m_halfW = 640, m_halfH = 360;
    std::array<GpuImage, 2> m_halfDepth{};
    std::array<GpuImage, 2> m_cloudImg{};
    std::array<VkFramebuffer, 2> m_depthDownFB{};
    std::array<VkFramebuffer, 2> m_cloudFB{};
    std::array<VkDescriptorSet, 2> m_cloudPassDesc{};
    std::array<VkDescriptorSet, 2> m_cloudCompDesc{};

    uint32_t m_bloomW = 320, m_bloomH = 180;
    std::array<GpuImage, 2> m_bloomImg{};
    std::array<VkFramebuffer, 2> m_bloomFB{};
    VkDescriptorSet m_sceneDepthOnlyDesc = VK_NULL_HANDLE;
    VkDescriptorSet m_hdrColorOnlyDesc = VK_NULL_HANDLE;
    std::array<VkDescriptorSet, 2> m_bloomOnlyDesc{};
    std::array<VkDescriptorSet, 2> m_postComposeDesc{};

    // Render passes
    VkRenderPass m_shadowPass = VK_NULL_HANDLE;
    VkRenderPass m_cubemapPass = VK_NULL_HANDLE;
    VkRenderPass m_hdrOpaquePass = VK_NULL_HANDLE;
    VkRenderPass m_depthDownPass = VK_NULL_HANDLE;
    VkRenderPass m_cloudPass = VK_NULL_HANDLE;
    VkRenderPass m_hdrTransPass = VK_NULL_HANDLE;
    VkRenderPass m_bloomPass = VK_NULL_HANDLE;
    VkRenderPass m_finalPass = VK_NULL_HANDLE;

    // Pipeline layouts & pipelines
    VkPipelineLayout m_meshPipeLayout = VK_NULL_HANDLE;
    VkPipelineLayout m_shadowPipeLayout = VK_NULL_HANDLE;
    VkPipelineLayout m_skyPipeLayout = VK_NULL_HANDLE;
    VkPipelineLayout m_transPipeLayout = VK_NULL_HANDLE;
    VkPipelineLayout m_cloudPipeLayout = VK_NULL_HANDLE;
    VkPipelineLayout m_singlePostLayout = VK_NULL_HANDLE;
    VkPipelineLayout m_postComposeLayout = VK_NULL_HANDLE;
    VkPipelineLayout m_hudPipeLayout = VK_NULL_HANDLE;

    VkPipeline m_shadowPipe = VK_NULL_HANDLE;
    VkPipeline m_skyPipe = VK_NULL_HANDLE;
    VkPipeline m_skyCubePipe = VK_NULL_HANDLE;
    VkPipeline m_pbrPipe = VK_NULL_HANDLE;
    VkPipeline m_pbrCubePipe = VK_NULL_HANDLE;
    VkPipeline m_terrainPipe = VK_NULL_HANDLE;
    VkPipeline m_terrainCubePipe = VK_NULL_HANDLE;
    VkPipeline m_oceanPipe = VK_NULL_HANDLE;
    VkPipeline m_oceanCubePipe = VK_NULL_HANDLE;
    VkPipeline m_depthDownPipe = VK_NULL_HANDLE;
    VkPipeline m_cloudPipe = VK_NULL_HANDLE;
    VkPipeline m_cloudCompPipe = VK_NULL_HANDLE;
    VkPipeline m_transPipe = VK_NULL_HANDLE;
    VkPipeline m_transAddPipe = VK_NULL_HANDLE;
    VkPipeline m_bloomBrightPipe = VK_NULL_HANDLE;
    VkPipeline m_bloomBlurPipe = VK_NULL_HANDLE;
    VkPipeline m_postComposePipe = VK_NULL_HANDLE;
    VkPipeline m_hudPipe = VK_NULL_HANDLE;

    // Uploaded Procedural World & Aircraft GPU Assets
    GpuImage m_cloudNoise3D;
    GpuImage m_particleTex;
    GpuImage m_fontTex;
    VkDescriptorSet m_fontDescSet = VK_NULL_HANDLE;

    GpuMaterial m_matKestrel;
    GpuMaterial m_matViper;
    GpuMaterial m_matManta;
    GpuMaterial m_matRunway;
    GpuMaterial m_matWorldDetail;

    std::array<GpuAircraftModel, 3> m_aircraftModels{};
    std::vector<GpuTerrainChunk> m_terrainChunks;
    GpuMesh m_runwayMesh;
    GpuMesh m_apronMesh;
    GpuMesh m_oceanMesh;
    GpuMesh m_windsockClothMesh;
    std::array<GpuMesh, 20> m_propMeshes{};
    std::array<GpuMesh, 8> m_debrisMeshes{};

    // Dynamic transparent draw batches (rebuilt into mapped GPU vertex buffer each frame with zero allocations!)
    struct DynTransDraw {
        uint32_t firstVert = 0;
        uint32_t vertCount = 0;
        int mode = 2; // 2=particle, 3=decal, 4=ripple, 5=tracer
        float paramY = 0.0f;
        float softDepth = 4.0f;
        bool additive = false;
    };
    std::vector<Vertex> m_cpuTransVerts;
    std::vector<DynTransDraw> m_cpuTransDraws;

    // HUD builder
    HudBuilder m_hudBuilder;
};

} // namespace bw
