// BREAKWATER - the Vulkan renderer. Forward HDR rendering with multisampling, cascaded shadow maps,
// volumetric clouds (finite-step density sampling), a dynamic environment cube, bloom, eye adaptation and tone mapping.
// Every visible pixel, including text and menus, is produced here.
#pragma once

#include <array>
#include <string>
#include <utility>
#include <vector>

#include "core/math.h"
#include "render/aircraft_models.h"
#include "render/mesh.h"
#include "render/ui.h"
#include "render/vk_core.h"
#include "sim/sim.h"

namespace bw {

// Quality levels: 0 = low, 1 = medium, 2 = high. 'quality' is the preset; the three individual levels follow
// it unless they are set explicitly (-1 = follow the preset). None of them changes gameplay, AI or physics.
struct RenderOptions {
    int quality = 2;
    int shadowQuality = -1;      // shadow map resolution: 1024 / 1536 / 2048 per cascade
    int cloudQuality = -1;       // cloud layer resolution and number of density samples
    int reflectionQuality = -1;  // refresh rate of the environment cube used for reflections
    bool vsync = true;
    bool validation = false;
    int shadowLevel() const { return shadowQuality >= 0 ? shadowQuality : quality; }
    int cloudLevel() const { return cloudQuality >= 0 ? cloudQuality : quality; }
    int reflectionLevel() const { return reflectionQuality >= 0 ? reflectionQuality : quality; }
};

struct CameraView {
    Vec3 pos;
    Quat rot;                 // camera looks along its local -Z, +Y is up
    float fovY = 60.0f * kDegToRad;
    float nearZ = 0.35f;
};

struct FrameInput {
    const Sim* sim = nullptr;
    float alpha = 1.0f;       // interpolation factor between the previous and the current physics state
    float frameDt = 1.0f / 60.0f;
    double time = 0.0;        // presentation time in seconds (water, flutter)
    CameraView camera;
    const UiDraw* ui = nullptr;
    bool cameraCut = false;   // history buffers must not be reused (restart, view change)
    bool fullEnvRefresh = false;
    bool showWorld = true;
    std::string capturePath;  // when not empty, the finished frame is written to this BMP file
};

struct RenderStats {
    uint32_t drawCalls = 0;
    uint32_t triangles = 0;
    uint32_t terrainNodes = 0;
    uint32_t treeInstances = 0;
    uint32_t particles = 0;
    uint32_t shadowDraws = 0;
    float gpuMs[8] = {0, 0, 0, 0, 0, 0, 0, 0}; // shadows, environment, clouds, opaque, transparent, post, ui, total
    float cpuRenderMs = 0.0f;
    float exposure = 1.0f;
};

// Must match the FrameUbo block in shaders/common.glsl (std140; only mat4 and vec4 members).
struct FrameUbo {
    Mat4 viewProj, invViewProj, prevViewProj, shadowMat[4];
    Vec4 camPos, prevCamPos, camForward, sunDir, sunColor, skyZenith, skyHorizon, groundColor, fogParams, viewport;
    Vec4 cascadeSplits, shadowParams, terrainFine, terrainCoarse, heightCode, weatherParams, cloudParams, windParams, misc;
    Vec4 lights[8], lightColors[8], marks[24], markInfo[24], paved[8], pavedInfo[8], digitRects[4];
    Vec4 occPos[5], occRight[5], occForward[5];
};

struct PartBlock {
    Mat4 m[kMaxModelParts];
    Vec4 info;   // x, y = propeller disk opacity of engine 0 and 1; z = scorch amount; w = 1 for debris
    Vec4 info2;  // x = muzzle flash, y = wetness/age, z = navigation lights on, w = unused
};

struct TerrainNodeInstance { float x, z, size, level; };
struct TreeGpuInstance { float x, y, z, scale; float sinYaw, cosYaw, tint, type; };
struct ParticleGpu { float x, y, z, size; float r, g, b, a; float rot, cell, heat, soft; };
struct TracerGpu { float ax, ay, az, width; float bx, by, bz, glow; float r, g, b, a; };
struct DecalVertex { float x, y, z; float u, v; float kind, seed, alpha; };

struct MeshRange {
    uint32_t firstIndex = 0, indexCount = 0;
    int32_t vertexOffset = 0;
    Vec3 center;
    float radius = 0.0f;
};

class Renderer {
public:
    bool init(Gpu* gpu, const World* world, const std::string& assetDir, const RenderOptions& options, uint32_t width, uint32_t height);
    void shutdown();
    // Recreates the swapchain and all size-dependent targets. Returns false when the window has no area.
    bool resize(uint32_t width, uint32_t height);
    // Renders and presents one frame. Returns false when nothing was presented (swapchain out of date or minimized).
    bool render(const FrameInput& in);
    // Sets the preset; shadows, clouds and reflections all follow it.
    void setQuality(int quality);
    int quality() const { return m_options.quality; }
    const RenderOptions& options() const { return m_options; }
    const RenderStats& stats() const { return m_stats; }
    uint32_t width() const { return m_gpu->swapExtent.width; }
    uint32_t height() const { return m_gpu->swapExtent.height; }
    bool needsResize() const { return m_needsResize; }
    float loadSeconds() const { return m_loadSeconds; }
    const AircraftModel& model(AircraftType t) const { return m_models[static_cast<size_t>(t)]; }
    // Waits until every submitted frame has finished (used before captures are read and at shutdown).
    void waitForFrames();

private:
    // ---- set-up ----
    bool createSamplers();
    bool createWorldTextures();
    bool createProceduralTextures();
    bool createGeometry();
    bool createSceneryGeometry();
    bool createModels();
    bool createStaticTargets();
    bool createSizedTargets();
    void destroySizedTargets();
    bool createLayouts();
    bool createPipelines();
    void writeGlobalSet();
    void writeSizedSets();
    VkDescriptorSet makeImageSet(VkDescriptorSetLayout layout, const std::vector<std::pair<VkImageView, VkSampler>>& images, VkImageLayout layout0 = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    void updateImageSet(VkDescriptorSet set, const std::vector<std::pair<VkImageView, VkSampler>>& images, VkImageLayout layout0 = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    VkShaderModule shader(const char* name);
    bool uploadMesh(const MeshData& mesh, GpuBuffer& vb, GpuBuffer& ib);

    // ---- per frame ----
    struct FrameContext;
    void buildFrameUbo(FrameContext& fc, const FrameInput& in);
    void computeCascades(FrameContext& fc);
    void selectTerrain(FrameContext& fc);
    uint32_t selectNodes(TerrainNodeInstance* nodes, uint32_t capacity, Vec3 cam, const Frustum* frustum, float baseRange) const;
    void gatherAircraft(FrameContext& fc, const FrameInput& in);
    void gatherTrees(FrameContext& fc);
    void gatherParticles(FrameContext& fc, const FrameInput& in);
    void gatherDecals(FrameContext& fc, const FrameInput& in);
    void passShadows(FrameContext& fc);
    void passEnvironment(FrameContext& fc, const FrameInput& in);
    void passClouds(FrameContext& fc);
    void passOpaque(FrameContext& fc, const FrameInput& in);
    void passTransparent(FrameContext& fc, const FrameInput& in);
    void passPost(FrameContext& fc, const FrameInput& in);
    void passUi(FrameContext& fc, const FrameInput& in);
    void drawWorldGeometry(FrameContext& fc, uint32_t uboOffset, bool envCapture);
    void drawStatic(FrameContext& fc, VkPipeline pipe, VkPipelineLayout layout, bool shadow, int cascade);
    void drawMovableStatic(FrameContext& fc, VkPipelineLayout layout, bool shadow, int cascade, const MeshRange& range, const Mat4& model, Vec4 params);
    void drawTrees(FrameContext& fc, bool shadow, int cascade);
    void drawAircraftList(FrameContext& fc, bool shadow, int cascade, bool transparent);
    void beginPass(VkCommandBuffer cmd, const std::vector<VkRenderingAttachmentInfo>& colors, const VkRenderingAttachmentInfo* depth, uint32_t w, uint32_t h, uint32_t layers = 1);
    void setViewport(VkCommandBuffer cmd, uint32_t w, uint32_t h);
    uint32_t pushUbo(FrameContext& fc, const void* data, size_t bytes);
    bool writeCapture(const std::string& path);
    void gpuMark(FrameContext& fc, int index);

    Gpu* m_gpu = nullptr;
    const World* m_world = nullptr;
    std::string m_assetDir;
    RenderOptions m_options;
    RenderStats m_stats;
    bool m_needsResize = false;
    float m_loadSeconds = 0.0f;
    uint64_t m_frameIndex = 0;

    // Samplers.
    VkSampler m_sampLinearRepeat = VK_NULL_HANDLE, m_sampLinearClamp = VK_NULL_HANDLE, m_sampNearestClamp = VK_NULL_HANDLE;
    VkSampler m_sampShadow = VK_NULL_HANDLE, m_sampAnisoClamp = VK_NULL_HANDLE, m_sampRepeatPlain = VK_NULL_HANDLE;

    // Static textures.
    GpuImage m_texHeightFine, m_texHeightCoarse, m_texFeature, m_texShadowFine, m_texShadowCoarse, m_texWeather;
    GpuImage m_texNoise, m_texCloudNoise, m_texCloudDetail, m_texFont, m_texParticles;
    std::array<GpuImage, 3> m_texPaint, m_texPaintNormal;
    float m_digitRects[4][4] = {};

    // Render targets.
    GpuImage m_shadowMap;                 // depth array, one layer per cascade
    GpuImage m_envCapture, m_envFiltered; // cube maps
    GpuImage m_envDepth;
    GpuImage m_sceneMsaa, m_sceneDepthMsaa, m_sceneColor, m_sceneDepth;
    GpuImage m_cloudRaw, m_cloudRawDepth, m_cloudOut, m_cloudOutDepth, m_cloudPrev, m_cloudPrevDepth;
    std::array<GpuImage, 6> m_bloom;
    int m_bloomLevels = 5;
    GpuImage m_luminance;                 // 1x1 adapted luminance
    bool m_historyValid = false;
    uint32_t m_historyFrames = 0; // cloud frames accumulated since the history was last rejected
    bool m_luminanceValid = false;
    int m_envFacesPending = 6;
    int m_envNextFace = 0;
    Vec3 m_envPosition;

    // Geometry.
    GpuBuffer m_terrainVb, m_terrainIb, m_oceanVb, m_oceanIb;
    uint32_t m_terrainIndexCount = 0, m_oceanIndexCount = 0;
    GpuBuffer m_staticVb, m_staticIb;
    std::vector<MeshRange> m_staticRanges;
    MeshRange m_windsockRange, m_panelRange, m_rocketRange, m_engineBlockRange;
    Vec3 m_windsockPos;
    GpuBuffer m_treeVb, m_treeIb, m_treeInstanceBuffer;
    MeshRange m_treeMesh[2][3];           // [type][lod]
    struct TreeCell { uint32_t first = 0, count = 0; Vec3 center; float radius = 0.0f; int type = 0; };
    std::vector<TreeCell> m_treeCells;
    GpuBuffer m_aircraftVb, m_aircraftIb;
    std::array<AircraftModel, 3> m_models;

    // Terrain quadtree bounds (min and max height per node, per level).
    struct QuadLevel { int size = 0; std::vector<float> minH, maxH; };
    std::vector<QuadLevel> m_quadLevels;
    float m_quadOriginX = 0.0f, m_quadOriginZ = 0.0f;
    static constexpr int kQuadLevels = 8;
    static constexpr float kLeafSize = 128.0f;
    float m_lodBaseRange = 700.0f;

    // Layouts, sets and pipelines.
    VkDescriptorSetLayout m_layoutGlobal = VK_NULL_HANDLE, m_layoutAircraft = VK_NULL_HANDLE, m_layoutTex1 = VK_NULL_HANDLE, m_layoutTex2 = VK_NULL_HANDLE,
                          m_layoutTex3 = VK_NULL_HANDLE, m_layoutCloudTemporal = VK_NULL_HANDLE;
    VkPipelineLayout m_plGlobal = VK_NULL_HANDLE, m_plGlobalAircraft = VK_NULL_HANDLE, m_plGlobalTex2 = VK_NULL_HANDLE, m_plShadow = VK_NULL_HANDLE,
                     m_plShadowAircraft = VK_NULL_HANDLE, m_plTex1 = VK_NULL_HANDLE, m_plTex3 = VK_NULL_HANDLE, m_plCloudTemporal = VK_NULL_HANDLE;
    VkDescriptorSet m_setGlobal = VK_NULL_HANDLE, m_setParticles = VK_NULL_HANDLE, m_setCloudTemporal = VK_NULL_HANDLE, m_setEnvFilter = VK_NULL_HANDLE,
                    m_setTonemap = VK_NULL_HANDLE, m_setLuminance = VK_NULL_HANDLE, m_setFlare = VK_NULL_HANDLE, m_setUi = VK_NULL_HANDLE;
    std::array<VkDescriptorSet, 3> m_setAircraft{};
    std::array<VkDescriptorSet, 6> m_setBloom{};
    VkDescriptorSet m_setSceneColor = VK_NULL_HANDLE;

    VkPipeline m_pipeSky = VK_NULL_HANDLE, m_pipeTerrain = VK_NULL_HANDLE, m_pipeOcean = VK_NULL_HANDLE, m_pipeStatic = VK_NULL_HANDLE, m_pipeTree = VK_NULL_HANDLE,
               m_pipeAircraft = VK_NULL_HANDLE, m_pipeAircraftGlass = VK_NULL_HANDLE, m_pipeDecal = VK_NULL_HANDLE, m_pipeParticle = VK_NULL_HANDLE,
               m_pipeTracer = VK_NULL_HANDLE, m_pipeSkyEnv = VK_NULL_HANDLE, m_pipeTerrainEnv = VK_NULL_HANDLE, m_pipeOceanEnv = VK_NULL_HANDLE,
               m_pipeShadowStatic = VK_NULL_HANDLE, m_pipeShadowTree = VK_NULL_HANDLE, m_pipeShadowAircraft = VK_NULL_HANDLE, m_pipeClouds = VK_NULL_HANDLE,
               m_pipeCloudTemporal = VK_NULL_HANDLE, m_pipeEnvFilter = VK_NULL_HANDLE, m_pipeBloomDown = VK_NULL_HANDLE, m_pipeBloomUp = VK_NULL_HANDLE,
               m_pipeLuminance = VK_NULL_HANDLE, m_pipeTonemap = VK_NULL_HANDLE, m_pipeFlare = VK_NULL_HANDLE, m_pipeUi = VK_NULL_HANDLE;

    // Frames in flight.
    static constexpr int kFramesInFlight = 2;
    struct FrameResources {
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        VkSemaphore acquired = VK_NULL_HANDLE;
        GpuBuffer terrainNodes, particles, tracers, decals, ui;
        VkQueryPool queries = VK_NULL_HANDLE;
        bool queriesValid = false;
        bool submitted = false;
    };
    std::array<FrameResources, kFramesInFlight> m_frames;
    GpuBuffer m_captureBuffer;
    GpuBuffer m_dynUbo;          // frame constants and part matrices of all frames in flight
    size_t m_dynRegion = 0;      // bytes of m_dynUbo available to one frame
    uint32_t m_uboAlign = 256;
    uint32_t m_shadowRes = 2048;   // resolution in use (a corner of the allocated shadow map)
    uint64_t m_envFrameCounter = 0;
    uint32_t m_cloudW = 16, m_cloudH = 16;
    bool m_shaderFailure = false;

    // Persistent per-view state.
    Mat4 m_prevViewProj;
    Vec3 m_prevCamPos;
    bool m_prevValid = false;
    float m_adaptedGuess = 0.2f;
    double m_timestampPeriod = 1.0;
    uint32_t m_swapImageIndex = 0;
};

} // namespace bw
