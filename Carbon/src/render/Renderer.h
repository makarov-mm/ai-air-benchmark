#pragma once

#include <string>
#include <vector>
#include <array>
#include <cstdint>

#include "render/VulkanContext.h"
#include "render/HudRenderer.h"
#include "assets/ProceduralAssets.h"
#include "assets/FontAtlas.h"
#include "core/GameSim.h"

namespace bw {

struct GpuMesh {
    GpuBuffer vertexBuffer;
    GpuBuffer indexBuffer;
    uint32_t indexCount = 0;
    uint32_t triangleCount = 0;
    float boundingRadius = 1.0f;
};

struct QualitySettings {
    int preset = 2; // 0 = Low, 1 = Medium, 2 = High (Default)
    uint32_t shadowMapResolution = 2048;
    int cloudRaymarchSteps = 36;
    bool dynamicCubemapUpdates = true;
};

class Renderer {
public:
    Renderer() = default;
    ~Renderer();

    bool Initialize(
        VulkanContext& vk,
        const World& world,
        const std::string& shaderDir,
        std::string& outError);

    void Shutdown(VulkanContext& vk);

    bool OnResize(VulkanContext& vk, std::string& outError);
    void CycleQualityPreset(VulkanContext& vk);
    int GetQualityPreset() const { return m_quality.preset; }
    void NotifyMissionRestart() {
        m_forceFullCubemapRefresh = true;
        m_resetTemporalHistory = true;
    }

    void RenderFrame(
        VulkanContext& vk,
        VkCommandBuffer cmd,
        uint32_t swapchainImageIndex,
        GameSim& sim,
        bool cleanCaptureModeF2,
        bool showControlsHelpH,
        bool showDiagnosticsF3,
        bool isBenchmarkMode,
        float benchmarkTimeSec,
        float frameDt,
        float fps,
        float cpuFrameMs,
        float gpuFrameMs);

    uint32_t GetLastVisibleTriangles() const { return m_lastVisibleTriangles; }
    uint32_t GetLastDrawCalls() const { return m_lastDrawCalls; }

private:
    struct alignas(16) SceneUboData {
        Mat4 view;
        Mat4 proj;
        Mat4 viewProj;
        Mat4 invViewProj;
        Mat4 prevViewProj;
        Mat4 shadowViewProj[3];
        Vec4 shadowSplits;
        Vec4 cameraPosTime;
        Vec4 sunDirIntensity;
        Vec4 sunColorExposure;
        Vec4 skyHorizonColor;
        Vec4 skyZenithColor;
        Vec4 viewportParams;
        Vec4 qualityParams;
        Vec4 wheelContactWorld[3];
        Vec4 flashLightPosRadius[8];
        Vec4 flashLightColorIntensity[8];
    };

    struct alignas(16) DecalUboData {
        Vec4 decals[128];
    };

    struct alignas(16) ObjectPushData {
        Mat4 model;
        Vec4 tintAndMode;
        Vec4 customParams;
    };

    struct alignas(16) ShadowPushData {
        Mat4 model;
        Mat4 lightViewProj;
    };

    struct ParticleVertex {
        Vec3 worldPos;
        Vec2 uv;
        Vec4 color;
        Vec4 params;
    };

    struct GpuAircraftMeshes {
        GpuMesh fuselageCore;
        GpuMesh leftWingIntact;
        GpuMesh leftWingStump;
        GpuMesh rightWingIntact;
        GpuMesh rightWingStump;
        GpuMesh tailIntact;
        GpuMesh tailStump;

        GpuMesh leftAileron;   Vec3 leftAileronPivot;   Vec3 leftAileronAxis;
        GpuMesh rightAileron;  Vec3 rightAileronPivot;  Vec3 rightAileronAxis;
        GpuMesh leftFlap;      Vec3 leftFlapPivot;      Vec3 leftFlapAxis;
        GpuMesh rightFlap;     Vec3 rightFlapPivot;     Vec3 rightFlapAxis;
        GpuMesh elevator;      Vec3 elevatorPivot;      Vec3 elevatorAxis;
        GpuMesh rudder;        Vec3 rudderPivot;        Vec3 rudderAxis;

        GpuMesh leftGearStrut;  Vec3 leftGearStrutPivot;  Vec3 leftGearStrutAxis;
        GpuMesh rightGearStrut; Vec3 rightGearStrutPivot; Vec3 rightGearStrutAxis;
        GpuMesh tailGearStrut;  Vec3 tailGearStrutPivot;  Vec3 tailGearStrutAxis;
        GpuMesh leftGearDoor;   Vec3 leftGearDoorPivot;   Vec3 leftGearDoorAxis;
        GpuMesh rightGearDoor;  Vec3 rightGearDoorPivot;  Vec3 rightGearDoorAxis;
        GpuMesh leftWheel;      Vec3 leftWheelPivot;      Vec3 leftWheelAxis;
        GpuMesh rightWheel;     Vec3 rightWheelPivot;     Vec3 rightWheelAxis;
        GpuMesh tailWheel;      Vec3 tailWheelPivot;      Vec3 tailWheelAxis;

        int numProps = 1;
        std::array<Vec3, 2> propHubLocal{};
        GpuMesh propSpinner;
        GpuMesh propBladesLowRpm;
        GpuMesh propBlurDiskHighRpm;
        GpuMesh canopyGlass;
        GpuMesh rocketRail;
        GpuMesh rocketBody;

        GpuMesh lod1Mesh;
        GpuMesh lod2Mesh;
    };

    bool UploadMesh(VulkanContext& vk, const MeshData& src, GpuMesh& outMesh);
    void DestroyMesh(VulkanContext& vk, GpuMesh& mesh);

    bool CreateRenderTargetsAndFramebuffers(VulkanContext& vk, std::string& outError);
    void DestroyRenderTargetsAndFramebuffers(VulkanContext& vk);
    bool CreateShadowResources(VulkanContext& vk, std::string& outError);
    void DestroyShadowResources(VulkanContext& vk);
    bool CreateCubemapResources(VulkanContext& vk, std::string& outError);
    void DestroyCubemapResources(VulkanContext& vk);

    bool CreateDescriptorLayoutsAndSets(VulkanContext& vk, std::string& outError);
    void UpdateResolutionDescriptorSets(VulkanContext& vk);
    bool CreatePipelines(VulkanContext& vk, const std::string& shaderDir, std::string& outError);
    void DestroyPipelines(VulkanContext& vk);

    void ComputeStabilizedShadowCascades(const CameraSystem& cam, float aspect, Mat4 outLightVP[3]);
    void RecordCubemapFaceUpdate(
        VulkanContext& vk,
        VkCommandBuffer cmd,
        uint32_t frameIdx,
        int faceIdx,
        const GameSim& sim);

    void DrawMesh(VkCommandBuffer cmd, const GpuMesh& mesh);
    void DrawArticulatedAircraft(
        VkCommandBuffer cmd,
        VkPipelineLayout layout,
        bool isShadowPass,
        const Mat4& shadowVP,
        const AircraftState& ac,
        float interpAlpha,
        const Vec3& camPos,
        int decalStart,
        int decalCount,
        bool transparentPassOnly);

    QualitySettings m_quality{};
    std::string m_shaderDir;

    // Static assets & font
    AllProceduralAssets m_cpuAssets;
    FontAtlas m_fontAtlas;

    std::array<GpuAircraftMeshes, 3> m_gpuAircraft{};
    std::array<GpuMesh, 3> m_gpuDetachedWing{};
    std::array<GpuMesh, 3> m_gpuDetachedTail{};
    GpuMesh m_gpuDebrisCowling;
    GpuMesh m_gpuDebrisPropBlade;
    GpuMesh m_gpuDebrisEngineBlock;
    GpuMesh m_gpuDebrisMetalShard;
    GpuMesh m_gpuActiveRocket;
    GpuMesh m_gpuTracerBolt;

    GpuMesh m_gpuTerrain;
    GpuMesh m_gpuRunway;
    GpuMesh m_gpuOcean;
    GpuMesh m_gpuWindsockPole;
    GpuMesh m_gpuWindsockCone;
    GpuMesh m_gpuTree;
    std::array<GpuMesh, 16> m_gpuScenery{};

    GpuImage m_albedoTex;
    GpuImage m_normalTex;
    GpuImage m_pbrTex;
    GpuImage m_fontTex;

    VkSampler m_linearAnisoSampler = VK_NULL_HANDLE;
    VkSampler m_linearClampSampler = VK_NULL_HANDLE;
    VkSampler m_shadowCompareSampler = VK_NULL_HANDLE;
    VkSampler m_cubemapSampler = VK_NULL_HANDLE;

    // Dynamic Environment Cubemap (128x128 x 6 faces, 5 mips)
    static constexpr uint32_t kCubemapSize = 128;
    static constexpr uint32_t kCubemapMips = 5;
    GpuImage m_envCubemap;
    GpuImage m_envCubeDepth;
    VkRenderPass m_cubemapRenderPass = VK_NULL_HANDLE;
    std::array<VkImageView, 6> m_cubemapFaceViews{};
    std::array<VkFramebuffer, 6> m_cubemapFramebuffers{};
    bool m_cubemapInitializedLayout = false;
    bool m_forceFullCubemapRefresh = true;
    uint32_t m_nextCubemapFace = 0;

    // 3-Cascade Shadow Map Array
    GpuImage m_shadowCascadeArray;
    VkRenderPass m_shadowRenderPass = VK_NULL_HANDLE;
    std::array<VkImageView, 3> m_shadowCascadeViews{};
    std::array<VkFramebuffer, 3> m_shadowFramebuffers{};

    // Resolution-dependent HDR, Depth, Cloud & Bloom targets
    GpuImage m_hdrColor;
    GpuImage m_hdrDepth;
    GpuImage m_opaqueDepthCopy;
    std::array<GpuImage, 2> m_cloudHalf{};
    GpuImage m_bloomA;
    GpuImage m_bloomB;

    VkRenderPass m_hdrOpaqueRenderPass = VK_NULL_HANDLE;
    VkRenderPass m_hdrLoadRenderPass = VK_NULL_HANDLE;      // Loads hdrColor + hdrDepth for Ocean, Cloud composite & Transparents
    VkRenderPass m_cloudHalfRenderPass = VK_NULL_HANDLE;
    VkRenderPass m_bloomRenderPass = VK_NULL_HANDLE;
    VkRenderPass m_swapchainRenderPass = VK_NULL_HANDLE;

    VkFramebuffer m_hdrOpaqueFramebuffer = VK_NULL_HANDLE;
    VkFramebuffer m_hdrLoadFramebuffer = VK_NULL_HANDLE;
    std::array<VkFramebuffer, 2> m_cloudHalfFramebuffers{};
    VkFramebuffer m_bloomFramebufferA = VK_NULL_HANDLE;
    VkFramebuffer m_bloomFramebufferB = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> m_swapchainFramebuffers;

    bool m_cloudHistoryInitialized = false;
    uint32_t m_cloudPingPong = 0;
    bool m_resetTemporalHistory = true;
    Mat4 m_prevViewProj = Mat4::Identity();
    float m_adaptedExposure = 0.92f;

    // Per-frame dynamic ring buffers (SceneUBO main + 6 cubemap SceneUBOs, DecalUBO, Particle VB, UI VB)
    static constexpr size_t kMaxParticleVertices = CombatSystem::kMaxParticles * 6;
    static constexpr size_t kMaxUiVertices = 32768;
    struct PerFrameBuffers {
        GpuBuffer mainSceneUbo;
        std::array<GpuBuffer, 6> cubeSceneUbos;
        GpuBuffer decalUbo;
        GpuBuffer particleVb;
        GpuBuffer uiVb;
    };
    std::array<PerFrameBuffers, VulkanContext::kFramesInFlight> m_frameBuffers{};

    // Descriptor Pool, Layouts & Sets
    VkDescriptorPool m_descriptorPool = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_sceneSetLayout = VK_NULL_HANDLE;       // set 0: SceneUBO + textures + shadow + cubemap + decals
    VkDescriptorSetLayout m_depthCloudSetLayout = VK_NULL_HANDLE;  // set 1: depth + cloud half
    VkDescriptorSetLayout m_singleTexSetLayout = VK_NULL_HANDLE;   // bloom & UI font
    VkDescriptorSetLayout m_tonemapSetLayout = VK_NULL_HANDLE;     // hdr + bloom + depth

    std::array<VkDescriptorSet, VulkanContext::kFramesInFlight> m_mainSceneSets{};
    std::array<std::array<VkDescriptorSet, 6>, VulkanContext::kFramesInFlight> m_cubeSceneSets{};
    VkDescriptorSet m_oceanDepthSet = VK_NULL_HANDLE;
    std::array<VkDescriptorSet, 2> m_cloudMarchSets{};
    std::array<VkDescriptorSet, 2> m_cloudCompositeSets{};
    VkDescriptorSet m_bloomExtractSet = VK_NULL_HANDLE;
    VkDescriptorSet m_bloomBlurSet = VK_NULL_HANDLE;
    VkDescriptorSet m_tonemapSet = VK_NULL_HANDLE;
    VkDescriptorSet m_uiFontSet = VK_NULL_HANDLE;

    // Pipelines & Layouts
    VkPipelineLayout m_shadowPipelineLayout = VK_NULL_HANDLE;
    VkPipelineLayout m_pbrPipelineLayout = VK_NULL_HANDLE;
    VkPipelineLayout m_oceanPipelineLayout = VK_NULL_HANDLE;
    VkPipelineLayout m_cloudPipelineLayout = VK_NULL_HANDLE;
    VkPipelineLayout m_particlePipelineLayout = VK_NULL_HANDLE;
    VkPipelineLayout m_bloomPipelineLayout = VK_NULL_HANDLE;
    VkPipelineLayout m_tonemapPipelineLayout = VK_NULL_HANDLE;
    VkPipelineLayout m_uiPipelineLayout = VK_NULL_HANDLE;

    VkPipeline m_shadowPipeline = VK_NULL_HANDLE;
    VkPipeline m_skyPipeline = VK_NULL_HANDLE;
    VkPipeline m_skyCubePipeline = VK_NULL_HANDLE;
    VkPipeline m_pbrOpaquePipeline = VK_NULL_HANDLE;
    VkPipeline m_pbrCubePipeline = VK_NULL_HANDLE;
    VkPipeline m_pbrDoubleSidedPipeline = VK_NULL_HANDLE;
    VkPipeline m_pbrAlphaPipeline = VK_NULL_HANDLE;
    VkPipeline m_oceanPipeline = VK_NULL_HANDLE;
    VkPipeline m_cloudMarchPipeline = VK_NULL_HANDLE;
    VkPipeline m_cloudCompositePipeline = VK_NULL_HANDLE;
    VkPipeline m_particleAlphaPipeline = VK_NULL_HANDLE;
    VkPipeline m_particleAdditivePipeline = VK_NULL_HANDLE;
    VkPipeline m_bloomPipeline = VK_NULL_HANDLE;
    VkPipeline m_tonemapPipeline = VK_NULL_HANDLE;
    VkPipeline m_uiPipeline = VK_NULL_HANDLE;

    HudRenderer m_hudRenderer;
    std::vector<UiVertex> m_scratchUiVerts;
    std::vector<ParticleVertex> m_scratchAlphaParticles;
    std::vector<ParticleVertex> m_scratchAdditiveParticles;

    uint32_t m_lastVisibleTriangles = 0;
    uint32_t m_lastDrawCalls = 0;
};

} // namespace bw
