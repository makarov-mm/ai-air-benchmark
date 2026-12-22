// BREAKWATER - renderer core: resources, frame orchestration, terrain selection, shadows cascades set-up,
// tone mapping, UI and capture. The individual scene passes live in renderer_scene.cpp and renderer_fx.cpp.
#include "render/renderer.h"

#include <algorithm>
#include <cstring>

#include "core/util.h"
#include "render/font.h"
#include "render/renderer_internal.h"
#include "render/textures.h"

namespace bw {

// ---------------------------------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------------------------------
VkRenderingAttachmentInfo colorAttachment(VkImageView view, VkAttachmentLoadOp load, VkAttachmentStoreOp store, float r, float g, float b, float a, VkImageLayout layout) {
    VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    att.imageView = view;
    att.imageLayout = layout;
    att.loadOp = load;
    att.storeOp = store;
    att.clearValue.color = {{r, g, b, a}};
    return att;
}

VkRenderingAttachmentInfo depthAttachment(VkImageView view, VkAttachmentLoadOp load, VkAttachmentStoreOp store, float clearDepth, VkImageLayout layout) {
    VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    att.imageView = view;
    att.imageLayout = layout;
    att.loadOp = load;
    att.storeOp = store;
    att.clearValue.depthStencil = {clearDepth, 0};
    return att;
}

void Renderer::setViewport(VkCommandBuffer cmd, uint32_t w, uint32_t h) {
    VkViewport vp{0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), 0.0f, 1.0f};
    VkRect2D sc{{0, 0}, {w, h}};
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &sc);
}

void Renderer::beginPass(VkCommandBuffer cmd, const std::vector<VkRenderingAttachmentInfo>& colors, const VkRenderingAttachmentInfo* depth, uint32_t w, uint32_t h, uint32_t layers) {
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {w, h}};
    ri.layerCount = layers;
    ri.colorAttachmentCount = static_cast<uint32_t>(colors.size());
    ri.pColorAttachments = colors.empty() ? nullptr : colors.data();
    ri.pDepthAttachment = depth;
    vkCmdBeginRendering(cmd, &ri);
    setViewport(cmd, w, h);
}

uint32_t Renderer::pushUbo(FrameContext& fc, const void* data, size_t bytes) {
    size_t offset = fc.uboCursor;
    size_t aligned = (bytes + m_uboAlign - 1) / m_uboAlign * m_uboAlign;
    if (offset + aligned > fc.uboEnd) {
        // Out of space for this frame: reuse the last block (visual glitch instead of memory corruption).
        offset = fc.uboEnd - aligned;
    } else {
        fc.uboCursor += aligned;
    }
    std::memcpy(static_cast<uint8_t*>(m_dynUbo.mapped) + offset, data, bytes);
    return static_cast<uint32_t>(offset);
}

void Renderer::gpuMark(FrameContext& fc, int index) {
    if (fc.fr->queries) vkCmdWriteTimestamp2(fc.cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, fc.fr->queries, static_cast<uint32_t>(index));
}

VkShaderModule Renderer::shader(const char* name) {
    std::string path = joinPath(joinPath(m_assetDir, "shaders"), std::string(name) + ".spv");
    VkShaderModule m = m_gpu->loadShader(path);
    if (m == VK_NULL_HANDLE) {
        logError("Shader module could not be loaded: %s", path.c_str());
        m_shaderFailure = true;
    }
    return m;
}

bool Renderer::uploadMesh(const MeshData& mesh, GpuBuffer& vb, GpuBuffer& ib) {
    if (mesh.vertices.empty() || mesh.indices.empty()) return false;
    if (!m_gpu->createBuffer(mesh.vertices.size() * sizeof(Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false, vb)) return false;
    if (!m_gpu->createBuffer(mesh.indices.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false, ib)) return false;
    return m_gpu->uploadBuffer(vb, mesh.vertices.data(), mesh.vertices.size() * sizeof(Vertex)) &&
           m_gpu->uploadBuffer(ib, mesh.indices.data(), mesh.indices.size() * sizeof(uint32_t));
}

VkDescriptorSet Renderer::makeImageSet(VkDescriptorSetLayout layout, const std::vector<std::pair<VkImageView, VkSampler>>& images, VkImageLayout layout0) {
    VkDescriptorSet set = m_gpu->allocateSet(layout);
    updateImageSet(set, images, layout0);
    return set;
}

void Renderer::updateImageSet(VkDescriptorSet set, const std::vector<std::pair<VkImageView, VkSampler>>& images, VkImageLayout layout0) {
    std::vector<VkDescriptorImageInfo> infos(images.size());
    std::vector<VkWriteDescriptorSet> writes(images.size());
    for (size_t i = 0; i < images.size(); ++i) {
        infos[i] = {images[i].second, images[i].first, layout0};
        writes[i] = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        writes[i].dstSet = set;
        writes[i].dstBinding = static_cast<uint32_t>(i);
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = &infos[i];
    }
    vkUpdateDescriptorSets(m_gpu->device, static_cast<uint32_t>(writes.size()), writes.data(), 0, nullptr);
}

// Uploads explicit mip levels (level 0 first) of a single-layer 2D image.
static bool uploadMipChain(Gpu& gpu, GpuImage& img, const std::vector<std::vector<uint8_t>>& mips) {
    size_t total = 0;
    for (const auto& m : mips) total += m.size();
    GpuBuffer staging;
    if (!gpu.createBuffer(total, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, staging)) return false;
    std::vector<VkBufferImageCopy> regions;
    size_t offset = 0;
    uint32_t w = img.width, h = img.height;
    for (size_t i = 0; i < mips.size(); ++i) {
        std::memcpy(static_cast<uint8_t*>(staging.mapped) + offset, mips[i].data(), mips[i].size());
        VkBufferImageCopy r{};
        r.bufferOffset = offset;
        r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, static_cast<uint32_t>(i), 0, 1};
        r.imageExtent = {w, h, 1};
        regions.push_back(r);
        offset += mips[i].size();
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    VkCommandBuffer cmd = gpu.beginOneTime();
    gpu.barrier(cmd, img.image, img.aspect, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, img.mips, 0, 1);
    vkCmdCopyBufferToImage(cmd, staging.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, static_cast<uint32_t>(regions.size()), regions.data());
    gpu.barrier(cmd, img.image, img.aspect, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, img.mips, 0, 1);
    gpu.endOneTime(cmd);
    img.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    gpu.destroyBuffer(staging);
    return true;
}

// Builds a 16-bit height texture with a full box-filtered mip chain computed on the CPU.
static bool createHeightTexture(Gpu& gpu, const std::vector<float>& heights, int size, GpuImage& out) {
    uint32_t mipCount = 1;
    for (int s = size; s > 1; s /= 2) ++mipCount;
    ImageDesc d;
    d.width = d.height = static_cast<uint32_t>(size);
    d.mips = mipCount;
    d.format = VK_FORMAT_R16_UNORM;
    d.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (!gpu.createImage(d, out)) return false;
    std::vector<std::vector<uint8_t>> mips(mipCount);
    std::vector<float> cur = heights;
    int s = size;
    for (uint32_t m = 0; m < mipCount; ++m) {
        mips[m].resize(static_cast<size_t>(s) * static_cast<size_t>(s) * 2);
        uint16_t* dst = reinterpret_cast<uint16_t*>(mips[m].data());
        for (size_t i = 0; i < static_cast<size_t>(s) * static_cast<size_t>(s); ++i) dst[i] = encodeHeight(cur[i]);
        if (s == 1) break;
        int ns = s / 2;
        std::vector<float> next(static_cast<size_t>(ns) * static_cast<size_t>(ns));
        for (int y = 0; y < ns; ++y) {
            for (int x = 0; x < ns; ++x) {
                size_t a = static_cast<size_t>(y * 2) * static_cast<size_t>(s) + static_cast<size_t>(x * 2);
                next[static_cast<size_t>(y) * static_cast<size_t>(ns) + static_cast<size_t>(x)] =
                    0.25f * (cur[a] + cur[a + 1] + cur[a + static_cast<size_t>(s)] + cur[a + static_cast<size_t>(s) + 1]);
            }
        }
        cur.swap(next);
        s = ns;
    }
    return uploadMipChain(gpu, out, mips);
}

static uint32_t fullMipCount(uint32_t w, uint32_t h) {
    uint32_t n = 1;
    while (w > 1 || h > 1) { w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1; ++n; }
    return n;
}

static bool createTextureRgba8(Gpu& gpu, const uint8_t* pixels, uint32_t w, uint32_t h, bool mips, VkFormat format, GpuImage& out) {
    ImageDesc d;
    d.width = w; d.height = h;
    d.mips = mips ? fullMipCount(w, h) : 1;
    d.format = format;
    d.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (!gpu.createImage(d, out)) return false;
    size_t bpp = (format == VK_FORMAT_R8_UNORM) ? 1 : 4;
    return gpu.uploadImage(out, pixels, static_cast<size_t>(w) * h * bpp, mips);
}

// ---------------------------------------------------------------------------------------------------
// Initialization
// ---------------------------------------------------------------------------------------------------
bool Renderer::init(Gpu* gpu, const World* world, const std::string& assetDir, const RenderOptions& options, uint32_t width, uint32_t height) {
    m_gpu = gpu;
    m_world = world;
    m_assetDir = assetDir;
    m_options = options;
    double t0 = nowSeconds();
    if (!m_gpu->createSwapchain(width, height, options.vsync)) {
        logError("The swapchain could not be created for a %ux%u window.", width, height);
        return false;
    }
    m_uboAlign = static_cast<uint32_t>(std::max<VkDeviceSize>(m_gpu->properties.limits.minUniformBufferOffsetAlignment, 16));
    m_timestampPeriod = static_cast<double>(m_gpu->properties.limits.timestampPeriod);

    // Per-frame resources.
    m_dynRegion = (sizeof(FrameUbo) + m_uboAlign) * 10 + (sizeof(PartBlock) + m_uboAlign) * 110;
    m_dynRegion = (m_dynRegion + 4095) / 4096 * 4096;
    if (!m_gpu->createBuffer(m_dynRegion * kFramesInFlight, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true, m_dynUbo)) return false;
    for (FrameResources& fr : m_frames) {
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = m_gpu->pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(m_gpu->device, &ai, &fr.cmd) != VK_SUCCESS) return false;
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        vkCreateFence(m_gpu->device, &fi, nullptr, &fr.fence);
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        vkCreateSemaphore(m_gpu->device, &si, nullptr, &fr.acquired);
        bool ok = m_gpu->createBuffer(sizeof(TerrainNodeInstance) * kMaxTerrainNodes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, true, fr.terrainNodes) &&
                  m_gpu->createBuffer(sizeof(ParticleGpu) * (kMaxParticles + 512), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, true, fr.particles) &&
                  m_gpu->createBuffer(sizeof(TracerGpu) * kMaxTracers, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, true, fr.tracers) &&
                  m_gpu->createBuffer(sizeof(DecalVertex) * kMaxDecalVertices, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, true, fr.decals) &&
                  m_gpu->createBuffer(sizeof(UiVertex) * kMaxUiVertices, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, true, fr.ui);
        if (!ok) return false;
        if (m_gpu->properties.limits.timestampComputeAndGraphics) {
            VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
            qi.queryCount = kGpuMarks;
            if (vkCreateQueryPool(m_gpu->device, &qi, nullptr, &fr.queries) != VK_SUCCESS) fr.queries = VK_NULL_HANDLE;
        }
    }

    if (!createSamplers() || !createLayouts()) return false;
    if (!createWorldTextures()) { logError("World textures could not be created."); return false; }
    if (!createProceduralTextures()) { logError("Procedural textures could not be created."); return false; }
    if (!createGeometry()) { logError("World geometry could not be created."); return false; }
    if (!createModels()) { logError("Aircraft models could not be created."); return false; }
    if (!createStaticTargets() || !createSizedTargets()) { logError("Render targets could not be created."); return false; }
    writeGlobalSet();
    writeSizedSets();
    if (!createPipelines() || m_shaderFailure) { logError("Render pipelines could not be created."); return false; }
    m_loadSeconds = static_cast<float>(nowSeconds() - t0);
    logInfo("Renderer ready in %.2f s (%ux%u, MSAA x%d, present mode %s).", static_cast<double>(m_loadSeconds), m_gpu->swapExtent.width,
            m_gpu->swapExtent.height, static_cast<int>(m_gpu->msaaSamples), presentModeText(m_gpu->presentMode));
    return true;
}

void Renderer::waitForFrames() {
    if (!m_gpu || !m_gpu->device) return;
    for (FrameResources& fr : m_frames) {
        if (fr.fence) vkWaitForFences(m_gpu->device, 1, &fr.fence, VK_TRUE, UINT64_MAX);
    }
    // Presentation requests are queued after the frame's fence: let the queue finish them too before a
    // swapchain or a render target is replaced. (Only used for resizing, quality changes and shutdown,
    // never in the normal frame loop.)
    vkQueueWaitIdle(m_gpu->queue);
}

void Renderer::shutdown() {
    if (!m_gpu || !m_gpu->device) return;
    waitForFrames();
    vkQueueWaitIdle(m_gpu->queue);
    destroySizedTargets();
    GpuImage* images[] = {&m_texHeightFine, &m_texHeightCoarse, &m_texFeature, &m_texShadowFine, &m_texShadowCoarse, &m_texWeather, &m_texNoise,
                          &m_texCloudNoise, &m_texCloudDetail, &m_texFont, &m_texParticles, &m_shadowMap, &m_envCapture, &m_envFiltered, &m_envDepth, &m_luminance};
    for (GpuImage* img : images) m_gpu->destroyImage(*img);
    for (int i = 0; i < 3; ++i) { m_gpu->destroyImage(m_texPaint[static_cast<size_t>(i)]); m_gpu->destroyImage(m_texPaintNormal[static_cast<size_t>(i)]); }
    GpuBuffer* buffers[] = {&m_terrainVb, &m_terrainIb, &m_oceanVb, &m_oceanIb, &m_staticVb, &m_staticIb, &m_treeVb, &m_treeIb, &m_treeInstanceBuffer,
                            &m_aircraftVb, &m_aircraftIb, &m_captureBuffer, &m_dynUbo};
    for (GpuBuffer* b : buffers) m_gpu->destroyBuffer(*b);
    for (FrameResources& fr : m_frames) {
        m_gpu->destroyBuffer(fr.terrainNodes);
        m_gpu->destroyBuffer(fr.particles);
        m_gpu->destroyBuffer(fr.tracers);
        m_gpu->destroyBuffer(fr.decals);
        m_gpu->destroyBuffer(fr.ui);
        if (fr.queries) vkDestroyQueryPool(m_gpu->device, fr.queries, nullptr);
        if (fr.fence) vkDestroyFence(m_gpu->device, fr.fence, nullptr);
        if (fr.acquired) vkDestroySemaphore(m_gpu->device, fr.acquired, nullptr);
        fr = FrameResources{};
    }
    m_gpu->destroySwapchain();
}

bool Renderer::createSamplers() {
    m_sampLinearRepeat = m_gpu->createSampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT, true, false, 16.0f);
    m_sampRepeatPlain = m_gpu->createSampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT, false, false, 16.0f);
    m_sampLinearClamp = m_gpu->createSampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, false, false, 16.0f);
    m_sampAnisoClamp = m_gpu->createSampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, true, false, 16.0f);
    m_sampNearestClamp = m_gpu->createSampler(VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, false, false, 0.0f);
    m_sampShadow = m_gpu->createSampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, false, true, 0.0f);
    return m_sampLinearRepeat && m_sampRepeatPlain && m_sampLinearClamp && m_sampAnisoClamp && m_sampNearestClamp && m_sampShadow;
}

bool Renderer::createWorldTextures() {
    const HeightField& fine = m_world->fine();
    const HeightField& coarse = m_world->coarse();
    if (!createHeightTexture(*m_gpu, fine.data, fine.size, m_texHeightFine)) return false;
    if (!createHeightTexture(*m_gpu, coarse.data, coarse.size, m_texHeightCoarse)) return false;
    if (!createHeightTexture(*m_gpu, m_world->fineShadow(), fine.size, m_texShadowFine)) return false;
    if (!createHeightTexture(*m_gpu, m_world->coarseShadow(), coarse.size, m_texShadowCoarse)) return false;
    if (!createTextureRgba8(*m_gpu, m_world->featureMap().data(), static_cast<uint32_t>(fine.size), static_cast<uint32_t>(fine.size), true, VK_FORMAT_R8G8B8A8_UNORM, m_texFeature)) return false;
    if (!createTextureRgba8(*m_gpu, m_world->weatherMap().data(), kWeatherSize, kWeatherSize, false, VK_FORMAT_R8G8B8A8_UNORM, m_texWeather)) return false;
    return true;
}

bool Renderer::createProceduralTextures() {
    std::vector<uint8_t> pixels;
    generateNoiseTexture(pixels);
    if (!createTextureRgba8(*m_gpu, pixels.data(), kNoiseTexSize, kNoiseTexSize, true, VK_FORMAT_R8G8B8A8_UNORM, m_texNoise)) return false;
    fontBuildAtlas(pixels);
    if (!createTextureRgba8(*m_gpu, pixels.data(), kFontAtlasW, kFontAtlasH, false, VK_FORMAT_R8_UNORM, m_texFont)) return false;
    generateParticleAtlas(pixels);
    if (!createTextureRgba8(*m_gpu, pixels.data(), kParticleAtlasSize, kParticleAtlasSize, true, VK_FORMAT_R8G8B8A8_UNORM, m_texParticles)) return false;
    {
        generateCloudNoise(pixels);
        ImageDesc d;
        d.width = d.height = d.depth = kCloudNoiseSize;
        d.format = VK_FORMAT_R8G8_UNORM;
        d.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (!m_gpu->createImage(d, m_texCloudNoise) || !m_gpu->uploadImage(m_texCloudNoise, pixels.data(), pixels.size(), false)) return false;
        generateCloudDetail(pixels);
        d.width = d.height = d.depth = kCloudDetailSize;
        d.format = VK_FORMAT_R8_UNORM;
        if (!m_gpu->createImage(d, m_texCloudDetail) || !m_gpu->uploadImage(m_texCloudDetail, pixels.data(), pixels.size(), false)) return false;
    }
    // Atlas rectangles of the runway numerals 3, 6, 1, 8 (ink box with a margin for the stroke width).
    const char digits[4] = {'3', '6', '1', '8'};
    for (int i = 0; i < 4; ++i) fontAtlasRect(digits[i] - 32, -0.6f, 8.6f, 4.6f, 1.4f, m_digitRects[i]);
    return true;
}

bool Renderer::createStaticTargets() {
    m_shadowRes = m_options.shadowLevel() >= 2 ? 2048u : (m_options.shadowLevel() == 1 ? 1536u : 1024u);
    ImageDesc d;
    d.width = d.height = kShadowAlloc;
    d.layers = 4;
    d.format = VK_FORMAT_D32_SFLOAT;
    d.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (!m_gpu->createImage(d, m_shadowMap)) return false;
    for (uint32_t i = 0; i < 4; ++i) m_shadowMap.subViews.push_back(m_gpu->createView(m_shadowMap, VK_IMAGE_VIEW_TYPE_2D, 0, 1, i, 1));

    ImageDesc e;
    e.width = e.height = kEnvSize;
    e.layers = 6;
    e.cube = true;
    e.mips = kEnvMips;
    e.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    e.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (!m_gpu->createImage(e, m_envCapture) || !m_gpu->createImage(e, m_envFiltered)) return false;
    // Sub views: [mip * 6 + face].
    for (uint32_t mip = 0; mip < kEnvMips; ++mip) {
        for (uint32_t face = 0; face < 6; ++face) {
            m_envCapture.subViews.push_back(m_gpu->createView(m_envCapture, VK_IMAGE_VIEW_TYPE_2D, mip, 1, face, 1));
            m_envFiltered.subViews.push_back(m_gpu->createView(m_envFiltered, VK_IMAGE_VIEW_TYPE_2D, mip, 1, face, 1));
        }
    }
    ImageDesc ed;
    ed.width = ed.height = kEnvSize;
    ed.format = VK_FORMAT_D32_SFLOAT;
    ed.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if (!m_gpu->createImage(ed, m_envDepth)) return false;

    ImageDesc l;
    l.width = l.height = 1;
    l.format = VK_FORMAT_R16_SFLOAT;
    l.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (!m_gpu->createImage(l, m_luminance)) return false;

    // Bring everything into its resting layout and clear the targets that are sampled before first being rendered.
    VkCommandBuffer cmd = m_gpu->beginOneTime();
    m_gpu->transition(cmd, m_shadowMap, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    for (uint32_t i = 0; i < 4; ++i) {
        VkRenderingAttachmentInfo da = depthAttachment(m_shadowMap.subViews[i], VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, 1.0f);
        beginPass(cmd, {}, &da, kShadowAlloc, kShadowAlloc);
        vkCmdEndRendering(cmd);
    }
    m_gpu->transition(cmd, m_shadowMap, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    m_gpu->transition(cmd, m_envCapture, VK_IMAGE_LAYOUT_GENERAL);
    m_gpu->transition(cmd, m_envFiltered, VK_IMAGE_LAYOUT_GENERAL);
    VkClearColorValue sky{{0.25f, 0.35f, 0.5f, 1.0f}};
    VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, kEnvMips, 0, 6};
    vkCmdClearColorImage(cmd, m_envCapture.image, VK_IMAGE_LAYOUT_GENERAL, &sky, 1, &all);
    vkCmdClearColorImage(cmd, m_envFiltered.image, VK_IMAGE_LAYOUT_GENERAL, &sky, 1, &all);
    m_gpu->transition(cmd, m_envDepth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    m_gpu->transition(cmd, m_luminance, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    {
        VkRenderingAttachmentInfo ca = colorAttachment(m_luminance.view, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, 0.3f, 0.3f, 0.3f, 1.0f);
        beginPass(cmd, {ca}, nullptr, 1, 1);
        vkCmdEndRendering(cmd);
    }
    m_gpu->transition(cmd, m_luminance, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    m_gpu->endOneTime(cmd);
    m_luminanceValid = false;
    m_envFacesPending = 6;
    return true;
}

bool Renderer::createSizedTargets() {
    uint32_t w = m_gpu->swapExtent.width, h = m_gpu->swapExtent.height;
    VkSampleCountFlagBits samples = m_gpu->msaaSamples;
    ImageDesc c;
    c.width = w; c.height = h;
    c.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    c.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (!m_gpu->createImage(c, m_sceneColor)) return false;
    ImageDesc dz;
    dz.width = w; dz.height = h;
    dz.format = VK_FORMAT_D32_SFLOAT;
    dz.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (!m_gpu->createImage(dz, m_sceneDepth)) return false;
    if (samples != VK_SAMPLE_COUNT_1_BIT) {
        ImageDesc cm = c;
        cm.samples = samples;
        cm.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        ImageDesc dm = dz;
        dm.samples = samples;
        dm.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        if (!m_gpu->createImage(cm, m_sceneMsaa) || !m_gpu->createImage(dm, m_sceneDepthMsaa)) return false;
    }
    // Cloud targets at reduced resolution.
    float scale = m_options.cloudLevel() >= 2 ? 0.75f : (m_options.cloudLevel() == 1 ? 0.5f : 0.36f);
    m_cloudW = std::max(16u, static_cast<uint32_t>(static_cast<float>(w) * scale + 0.5f));
    m_cloudH = std::max(16u, static_cast<uint32_t>(static_cast<float>(h) * scale + 0.5f));
    ImageDesc cc;
    cc.width = m_cloudW; cc.height = m_cloudH;
    cc.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    cc.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ImageDesc cd = cc;
    cd.format = VK_FORMAT_R16G16_SFLOAT;
    if (!m_gpu->createImage(cc, m_cloudRaw) || !m_gpu->createImage(cd, m_cloudRawDepth) || !m_gpu->createImage(cc, m_cloudOut) ||
        !m_gpu->createImage(cd, m_cloudOutDepth) || !m_gpu->createImage(cc, m_cloudPrev) || !m_gpu->createImage(cd, m_cloudPrevDepth)) return false;
    // Bloom chain.
    uint32_t bw = std::max(8u, w / 2), bh = std::max(8u, h / 2);
    m_bloomLevels = 0;
    for (int i = 0; i < 6; ++i) {
        ImageDesc b;
        b.width = bw; b.height = bh;
        b.format = VK_FORMAT_R16G16B16A16_SFLOAT;
        b.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        if (!m_gpu->createImage(b, m_bloom[static_cast<size_t>(i)])) return false;
        ++m_bloomLevels;
        if (bw <= 16 || bh <= 16) break;
        bw = std::max(8u, bw / 2);
        bh = std::max(8u, bh / 2);
    }
    if (!m_gpu->createBuffer(static_cast<VkDeviceSize>(w) * h * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, m_captureBuffer)) return false;

    VkCommandBuffer cmd = m_gpu->beginOneTime();
    GpuImage* sampled[] = {&m_cloudRaw, &m_cloudRawDepth, &m_cloudOut, &m_cloudOutDepth, &m_cloudPrev, &m_cloudPrevDepth};
    VkClearColorValue clear{{0.0f, 0.0f, 0.0f, 1.0f}};
    VkImageSubresourceRange one{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    for (GpuImage* img : sampled) {
        m_gpu->transition(cmd, *img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdClearColorImage(cmd, img->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &clear, 1, &one);
        m_gpu->transition(cmd, *img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    m_gpu->transition(cmd, m_sceneColor, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    m_gpu->transition(cmd, m_sceneDepth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    for (int i = 0; i < m_bloomLevels; ++i) m_gpu->transition(cmd, m_bloom[static_cast<size_t>(i)], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    if (samples != VK_SAMPLE_COUNT_1_BIT) {
        m_gpu->transition(cmd, m_sceneMsaa, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        m_gpu->transition(cmd, m_sceneDepthMsaa, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    }
    m_gpu->endOneTime(cmd);
    m_historyValid = false;
    m_prevValid = false;
    return true;
}

void Renderer::destroySizedTargets() {
    GpuImage* images[] = {&m_sceneMsaa, &m_sceneDepthMsaa, &m_sceneColor, &m_sceneDepth, &m_cloudRaw, &m_cloudRawDepth, &m_cloudOut, &m_cloudOutDepth,
                          &m_cloudPrev, &m_cloudPrevDepth};
    for (GpuImage* img : images) m_gpu->destroyImage(*img);
    for (GpuImage& b : m_bloom) m_gpu->destroyImage(b);
    m_gpu->destroyBuffer(m_captureBuffer);
}

bool Renderer::resize(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) return false;
    waitForFrames();
    if (!m_gpu->createSwapchain(width, height, m_options.vsync)) return false;
    destroySizedTargets();
    if (!createSizedTargets()) return false;
    writeSizedSets();
    m_needsResize = false;
    return true;
}

void Renderer::setQuality(int quality) {
    quality = clampi(quality, 0, 2);
    if (quality == m_options.quality && m_options.shadowQuality < 0 && m_options.cloudQuality < 0 && m_options.reflectionQuality < 0) return;
    m_options.quality = quality;
    m_options.shadowQuality = m_options.cloudQuality = m_options.reflectionQuality = -1;
    m_shadowRes = quality >= 2 ? 2048u : (quality == 1 ? 1536u : 1024u);
    // The cloud targets depend on the cloud quality level: rebuild the size-dependent targets.
    waitForFrames();
    destroySizedTargets();
    createSizedTargets();
    writeSizedSets();
}

// ---------------------------------------------------------------------------------------------------
// Layouts, descriptor sets, pipelines
// ---------------------------------------------------------------------------------------------------
bool Renderer::createLayouts() {
    const VkShaderStageFlags VF = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    {
        std::vector<VkDescriptorSetLayoutBinding> b;
        b.push_back({0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VF, nullptr});
        for (uint32_t i = 1; i <= 14; ++i) b.push_back({i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VF, nullptr});
        m_layoutGlobal = m_gpu->createSetLayout(b);
    }
    {
        std::vector<VkDescriptorSetLayoutBinding> b;
        b.push_back({0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VF, nullptr});
        b.push_back({1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VF, nullptr});
        b.push_back({2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VF, nullptr});
        m_layoutAircraft = m_gpu->createSetLayout(b);
    }
    auto texLayout = [&](uint32_t count) {
        std::vector<VkDescriptorSetLayoutBinding> b;
        for (uint32_t i = 0; i < count; ++i) b.push_back({i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VF, nullptr});
        return m_gpu->createSetLayout(b);
    };
    m_layoutTex1 = texLayout(1);
    m_layoutTex2 = texLayout(2);
    m_layoutTex3 = texLayout(3);
    {
        std::vector<VkDescriptorSetLayoutBinding> b;
        b.push_back({0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VF, nullptr});
        for (uint32_t i = 1; i <= 4; ++i) b.push_back({i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VF, nullptr});
        m_layoutCloudTemporal = m_gpu->createSetLayout(b);
    }
    m_plGlobal = m_gpu->createPipelineLayout({m_layoutGlobal}, 96, VF);
    m_plGlobalAircraft = m_gpu->createPipelineLayout({m_layoutGlobal, m_layoutAircraft}, 96, VF);
    m_plGlobalTex2 = m_gpu->createPipelineLayout({m_layoutGlobal, m_layoutTex2}, 96, VF);
    m_plShadow = m_gpu->createPipelineLayout({}, 96, VF);
    m_plShadowAircraft = m_gpu->createPipelineLayout({m_layoutAircraft}, 96, VF);
    m_plTex1 = m_gpu->createPipelineLayout({m_layoutTex1}, 64, VF);
    m_plTex3 = m_gpu->createPipelineLayout({m_layoutTex3}, 64, VF);
    m_plCloudTemporal = m_gpu->createPipelineLayout({m_layoutCloudTemporal}, 64, VF);

    m_setGlobal = m_gpu->allocateSet(m_layoutGlobal);
    m_setCloudTemporal = m_gpu->allocateSet(m_layoutCloudTemporal);
    m_setParticles = m_gpu->allocateSet(m_layoutTex2);
    m_setTonemap = m_gpu->allocateSet(m_layoutTex3);
    m_setLuminance = m_gpu->allocateSet(m_layoutTex1);
    m_setFlare = m_gpu->allocateSet(m_layoutTex3);
    m_setUi = m_gpu->allocateSet(m_layoutTex1);
    m_setEnvFilter = m_gpu->allocateSet(m_layoutTex1);
    m_setSceneColor = m_gpu->allocateSet(m_layoutTex1);
    for (VkDescriptorSet& s : m_setBloom) s = m_gpu->allocateSet(m_layoutTex1);
    for (VkDescriptorSet& s : m_setAircraft) s = m_gpu->allocateSet(m_layoutAircraft);
    return m_setGlobal && m_setUi && m_setAircraft[2];
}

static void writeUboBinding(VkDevice device, VkDescriptorSet set, VkBuffer buffer, VkDeviceSize range) {
    VkDescriptorBufferInfo bi{buffer, 0, range};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = set;
    w.dstBinding = 0;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    w.pBufferInfo = &bi;
    vkUpdateDescriptorSets(device, 1, &w, 0, nullptr);
}

static void writeImageBinding(VkDevice device, VkDescriptorSet set, uint32_t binding, VkImageView view, VkSampler sampler, VkImageLayout layout) {
    VkDescriptorImageInfo ii{sampler, view, layout};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = set;
    w.dstBinding = binding;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(device, 1, &w, 0, nullptr);
}

void Renderer::writeGlobalSet() {
    VkDevice dev = m_gpu->device;
    const VkImageLayout RO = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    writeUboBinding(dev, m_setGlobal, m_dynUbo.buffer, sizeof(FrameUbo));
    writeImageBinding(dev, m_setGlobal, 1, m_shadowMap.view, m_sampShadow, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    writeImageBinding(dev, m_setGlobal, 2, m_envFiltered.view, m_sampLinearClamp, VK_IMAGE_LAYOUT_GENERAL);
    writeImageBinding(dev, m_setGlobal, 5, m_texWeather.view, m_sampRepeatPlain, RO);
    writeImageBinding(dev, m_setGlobal, 6, m_texHeightFine.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setGlobal, 7, m_texHeightCoarse.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setGlobal, 8, m_texFeature.view, m_sampAnisoClamp, RO);
    writeImageBinding(dev, m_setGlobal, 9, m_texShadowFine.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setGlobal, 10, m_texShadowCoarse.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setGlobal, 11, m_texNoise.view, m_sampLinearRepeat, RO);
    writeImageBinding(dev, m_setGlobal, 12, m_texCloudNoise.view, m_sampRepeatPlain, RO);
    writeImageBinding(dev, m_setGlobal, 13, m_texCloudDetail.view, m_sampRepeatPlain, RO);
    writeImageBinding(dev, m_setGlobal, 14, m_texFont.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setUi, 0, m_texFont.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setEnvFilter, 0, m_envCapture.view, m_sampLinearClamp, VK_IMAGE_LAYOUT_GENERAL);
    writeUboBinding(dev, m_setCloudTemporal, m_dynUbo.buffer, sizeof(FrameUbo));
    for (size_t i = 0; i < 3; ++i) {
        writeUboBinding(dev, m_setAircraft[i], m_dynUbo.buffer, sizeof(PartBlock));
        if (m_texPaint[i].view) {
            writeImageBinding(dev, m_setAircraft[i], 1, m_texPaint[i].view, m_sampLinearRepeat, RO);
            writeImageBinding(dev, m_setAircraft[i], 2, m_texPaintNormal[i].view, m_sampLinearRepeat, RO);
        } else {
            writeImageBinding(dev, m_setAircraft[i], 1, m_texNoise.view, m_sampLinearRepeat, RO);
            writeImageBinding(dev, m_setAircraft[i], 2, m_texNoise.view, m_sampLinearRepeat, RO);
        }
    }
}

void Renderer::writeSizedSets() {
    VkDevice dev = m_gpu->device;
    const VkImageLayout RO = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    const VkImageLayout DRO = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    writeImageBinding(dev, m_setGlobal, 3, m_cloudOut.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setGlobal, 4, m_cloudOutDepth.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setCloudTemporal, 1, m_cloudRaw.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setCloudTemporal, 2, m_cloudRawDepth.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setCloudTemporal, 3, m_cloudPrev.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setCloudTemporal, 4, m_cloudPrevDepth.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setParticles, 0, m_sceneDepth.view, m_sampNearestClamp, DRO);
    writeImageBinding(dev, m_setParticles, 1, m_texParticles.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setTonemap, 0, m_sceneColor.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setTonemap, 1, m_bloom[0].view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setTonemap, 2, m_luminance.view, m_sampNearestClamp, RO);
    writeImageBinding(dev, m_setLuminance, 0, m_sceneColor.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setFlare, 0, m_sceneDepth.view, m_sampNearestClamp, DRO);
    writeImageBinding(dev, m_setFlare, 1, m_cloudOut.view, m_sampLinearClamp, RO);
    writeImageBinding(dev, m_setFlare, 2, m_luminance.view, m_sampNearestClamp, RO);
    writeImageBinding(dev, m_setSceneColor, 0, m_sceneColor.view, m_sampLinearClamp, RO);
    for (int i = 0; i < m_bloomLevels; ++i) writeImageBinding(dev, m_setBloom[static_cast<size_t>(i)], 0, m_bloom[static_cast<size_t>(i)].view, m_sampLinearClamp, RO);
}

// Vertex input for the shared mesh vertex. 'locations' is a bit mask of the attribute locations the vertex
// shader consumes (bit n = location n), so that no pipeline declares an attribute its shader does not read.
static void meshVertexLayout(PipelineDesc& d, uint32_t locations) {
    const VkVertexInputAttributeDescription all[7] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},  {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},   {2, 0, VK_FORMAT_R32G32_SFLOAT, 24},
        {3, 0, VK_FORMAT_R8G8B8A8_UNORM, 32},   {4, 0, VK_FORMAT_R32_UINT, 36},           {5, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
        {6, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 16}};
    d.bindings = {{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX}};
    if (locations & 0x60u) d.bindings.push_back({1, sizeof(TreeGpuInstance), VK_VERTEX_INPUT_RATE_INSTANCE});
    d.attributes.clear();
    for (uint32_t i = 0; i < 7; ++i) {
        if (locations & (1u << i)) d.attributes.push_back(all[i]);
    }
}

bool Renderer::createPipelines() {
    const VkFormat HDR = VK_FORMAT_R16G16B16A16_SFLOAT;
    const VkFormat DEPTH = VK_FORMAT_D32_SFLOAT;
    VkSampleCountFlagBits msaa = m_gpu->msaaSamples;
    VkShaderModule fsTri = shader("fullscreen.vert");

    auto scenePipe = [&](VkShaderModule vs, VkShaderModule fs, VkPipelineLayout layout, bool env) {
        PipelineDesc d;
        d.vs = vs; d.fs = fs; d.layout = layout;
        d.colorFormats = {HDR};
        d.depthFormat = DEPTH;
        d.samples = env ? VK_SAMPLE_COUNT_1_BIT : msaa;
        return d;
    };

    // --- Sky ---
    for (int env = 0; env < 2; ++env) {
        PipelineDesc d = scenePipe(fsTri, shader(env ? "sky_env.frag" : "sky.frag"), m_plGlobal, env != 0);
        d.cull = VK_CULL_MODE_NONE;
        d.depthWrite = false;
        (env ? m_pipeSkyEnv : m_pipeSky) = m_gpu->createPipeline(d);
    }
    // --- Terrain ---
    for (int env = 0; env < 2; ++env) {
        PipelineDesc d = scenePipe(shader("terrain.vert"), shader(env ? "terrain_env.frag" : "terrain.frag"), m_plGlobal, env != 0);
        d.bindings = {{0, sizeof(float) * 2, VK_VERTEX_INPUT_RATE_VERTEX}, {1, sizeof(TerrainNodeInstance), VK_VERTEX_INPUT_RATE_INSTANCE}};
        d.attributes = {{0, 0, VK_FORMAT_R32G32_SFLOAT, 0}, {1, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0}};
        if (env) d.cull = VK_CULL_MODE_NONE; // cube faces are rendered with mirrored views
        (env ? m_pipeTerrainEnv : m_pipeTerrain) = m_gpu->createPipeline(d);
    }
    // --- Ocean ---
    for (int env = 0; env < 2; ++env) {
        PipelineDesc d = scenePipe(shader("ocean.vert"), shader(env ? "ocean_env.frag" : "ocean.frag"), m_plGlobal, env != 0);
        d.bindings = {{0, sizeof(float) * 2, VK_VERTEX_INPUT_RATE_VERTEX}};
        d.attributes = {{0, 0, VK_FORMAT_R32G32_SFLOAT, 0}};
        d.cull = VK_CULL_MODE_NONE;
        (env ? m_pipeOceanEnv : m_pipeOcean) = m_gpu->createPipeline(d);
    }
    // --- Scenery and trees ---
    {
        PipelineDesc d = scenePipe(shader("static.vert"), shader("static.frag"), m_plGlobal, false);
        meshVertexLayout(d, 0x0Fu);
        m_pipeStatic = m_gpu->createPipeline(d);
        PipelineDesc t = scenePipe(shader("tree.vert"), shader("tree.frag"), m_plGlobal, false);
        meshVertexLayout(t, 0x6Bu);
        m_pipeTree = m_gpu->createPipeline(t);
    }
    // --- Aircraft ---
    {
        PipelineDesc d = scenePipe(shader("aircraft.vert"), shader("aircraft.frag"), m_plGlobalAircraft, false);
        meshVertexLayout(d, 0x1Fu);
        m_pipeAircraft = m_gpu->createPipeline(d);
        PipelineDesc g = scenePipe(shader("aircraft.vert"), shader("aircraft_glass.frag"), m_plGlobalAircraft, false);
        meshVertexLayout(g, 0x1Fu);
        g.samples = VK_SAMPLE_COUNT_1_BIT;
        g.blend = BlendMode::Premultiplied;
        g.depthWrite = false;
        g.cull = VK_CULL_MODE_NONE;
        m_pipeAircraftGlass = m_gpu->createPipeline(g);
    }
    // --- Decals (bullet holes and scorch marks on airframes) ---
    {
        PipelineDesc d = scenePipe(shader("decal.vert"), shader("decal.frag"), m_plGlobal, false);
        d.bindings = {{0, sizeof(DecalVertex), VK_VERTEX_INPUT_RATE_VERTEX}};
        d.attributes = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32_SFLOAT, 12}, {2, 0, VK_FORMAT_R32G32B32_SFLOAT, 20}};
        d.blend = BlendMode::Alpha;
        d.depthWrite = false;
        d.cull = VK_CULL_MODE_NONE;
        m_pipeDecal = m_gpu->createPipeline(d);
    }
    // --- Particles and tracers (single-sample pass on the resolved scene) ---
    {
        PipelineDesc d = scenePipe(shader("particle.vert"), shader("particle.frag"), m_plGlobalTex2, true);
        d.bindings = {{0, sizeof(ParticleGpu), VK_VERTEX_INPUT_RATE_INSTANCE}};
        d.attributes = {{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16}, {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 32}};
        d.blend = BlendMode::Premultiplied;
        d.depthWrite = false;
        d.cull = VK_CULL_MODE_NONE;
        m_pipeParticle = m_gpu->createPipeline(d);
        PipelineDesc t = scenePipe(shader("tracer.vert"), shader("tracer.frag"), m_plGlobalTex2, true);
        t.bindings = {{0, sizeof(TracerGpu), VK_VERTEX_INPUT_RATE_INSTANCE}};
        t.attributes = {{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16}, {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 32}};
        t.blend = BlendMode::Premultiplied;
        t.depthWrite = false;
        t.cull = VK_CULL_MODE_NONE;
        m_pipeTracer = m_gpu->createPipeline(t);
    }
    // --- Shadow casters ---
    {
        PipelineDesc d;
        d.vs = shader("shadow_static.vert");
        d.layout = m_plShadow;
        d.depthFormat = DEPTH;
        d.depthCompare = VK_COMPARE_OP_LESS_OR_EQUAL;
        d.cull = VK_CULL_MODE_NONE;
        d.depthBias = true;
        d.depthBiasConstant = 1.5f;
        d.depthBiasSlope = 2.2f;
        d.depthClamp = true;
        meshVertexLayout(d, 0x01u);
        m_pipeShadowStatic = m_gpu->createPipeline(d);
        PipelineDesc t = d;
        t.vs = shader("shadow_tree.vert");
        meshVertexLayout(t, 0x61u);
        m_pipeShadowTree = m_gpu->createPipeline(t);
        PipelineDesc a = d;
        a.vs = shader("shadow_aircraft.vert");
        a.layout = m_plShadowAircraft;
        meshVertexLayout(a, 0x11u);
        m_pipeShadowAircraft = m_gpu->createPipeline(a);
    }
    // --- Clouds ---
    {
        PipelineDesc d;
        d.vs = fsTri; d.fs = shader("clouds.frag"); d.layout = m_plGlobal;
        d.colorFormats = {HDR, VK_FORMAT_R16G16_SFLOAT};
        d.depthTest = false;
        d.cull = VK_CULL_MODE_NONE;
        m_pipeClouds = m_gpu->createPipeline(d);
        PipelineDesc t;
        t.vs = fsTri; t.fs = shader("cloud_temporal.frag"); t.layout = m_plCloudTemporal;
        t.colorFormats = {HDR, VK_FORMAT_R16G16_SFLOAT};
        t.depthTest = false;
        t.cull = VK_CULL_MODE_NONE;
        m_pipeCloudTemporal = m_gpu->createPipeline(t);
    }
    // --- Post processing ---
    auto postPipe = [&](const char* fs, VkPipelineLayout layout, VkFormat format, BlendMode blend) {
        PipelineDesc d;
        d.vs = fsTri; d.fs = shader(fs); d.layout = layout;
        d.colorFormats = {format};
        d.depthTest = false;
        d.cull = VK_CULL_MODE_NONE;
        d.blend = blend;
        return m_gpu->createPipeline(d);
    };
    m_pipeEnvFilter = postPipe("envfilter.frag", m_plTex1, HDR, BlendMode::Opaque);
    m_pipeBloomDown = postPipe("bloom_down.frag", m_plTex1, HDR, BlendMode::Opaque);
    m_pipeBloomUp = postPipe("bloom_up.frag", m_plTex1, HDR, BlendMode::Additive);
    m_pipeLuminance = postPipe("luminance.frag", m_plTex1, VK_FORMAT_R16_SFLOAT, BlendMode::Alpha);
    m_pipeTonemap = postPipe("tonemap.frag", m_plTex3, m_gpu->swapFormat, BlendMode::Opaque);
    {
        PipelineDesc d;
        d.vs = shader("flare.vert"); d.fs = shader("flare.frag"); d.layout = m_plTex3;
        d.colorFormats = {m_gpu->swapFormat};
        d.depthTest = false;
        d.cull = VK_CULL_MODE_NONE;
        d.blend = BlendMode::Additive;
        m_pipeFlare = m_gpu->createPipeline(d);
    }
    {
        PipelineDesc d;
        d.vs = shader("ui.vert"); d.fs = shader("ui.frag"); d.layout = m_plTex1;
        d.colorFormats = {m_gpu->swapFormat};
        d.depthTest = false;
        d.cull = VK_CULL_MODE_NONE;
        d.blend = BlendMode::Alpha;
        d.bindings = {{0, sizeof(UiVertex), VK_VERTEX_INPUT_RATE_VERTEX}};
        d.attributes = {{0, 0, VK_FORMAT_R32G32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32_SFLOAT, 8}, {2, 0, VK_FORMAT_R8G8B8A8_UNORM, 16}, {3, 0, VK_FORMAT_R32G32_SFLOAT, 20}};
        m_pipeUi = m_gpu->createPipeline(d);
    }
    VkPipeline all[] = {m_pipeSky, m_pipeTerrain, m_pipeOcean, m_pipeStatic, m_pipeTree, m_pipeAircraft, m_pipeAircraftGlass, m_pipeDecal, m_pipeParticle,
                        m_pipeTracer, m_pipeSkyEnv, m_pipeTerrainEnv, m_pipeOceanEnv, m_pipeShadowStatic, m_pipeShadowTree, m_pipeShadowAircraft, m_pipeClouds,
                        m_pipeCloudTemporal, m_pipeEnvFilter, m_pipeBloomDown, m_pipeBloomUp, m_pipeLuminance, m_pipeTonemap, m_pipeFlare, m_pipeUi};
    for (VkPipeline p : all) {
        if (p == VK_NULL_HANDLE) return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------
// World geometry: terrain patch, ocean disk and the quadtree bounds
// ---------------------------------------------------------------------------------------------------
bool Renderer::createGeometry() {
    // Terrain patch: 33 x 33 vertices with integer coordinates.
    {
        const int n = 32;
        std::vector<float> verts;
        std::vector<uint32_t> idx;
        for (int j = 0; j <= n; ++j) {
            for (int i = 0; i <= n; ++i) {
                verts.push_back(static_cast<float>(i));
                verts.push_back(static_cast<float>(j));
            }
        }
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < n; ++i) {
                uint32_t a = static_cast<uint32_t>(j * (n + 1) + i), b = a + 1, c = a + static_cast<uint32_t>(n + 1), d = c + 1;
                // Counter-clockwise when seen from above (+Y): (i, j), (i, j + 1), (i + 1, j).
                idx.insert(idx.end(), {a, c, b, b, c, d});
            }
        }
        m_terrainIndexCount = static_cast<uint32_t>(idx.size());
        if (!m_gpu->createBuffer(verts.size() * sizeof(float), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false, m_terrainVb) ||
            !m_gpu->createBuffer(idx.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false, m_terrainIb)) return false;
        m_gpu->uploadBuffer(m_terrainVb, verts.data(), verts.size() * sizeof(float));
        m_gpu->uploadBuffer(m_terrainIb, idx.data(), idx.size() * sizeof(uint32_t));
    }
    // Ocean disk in polar coordinates.
    {
        const int rings = 56, segs = 72;
        std::vector<float> verts;
        std::vector<uint32_t> idx;
        for (int r = 0; r <= rings; ++r) {
            for (int s = 0; s <= segs; ++s) {
                verts.push_back(static_cast<float>(r) / static_cast<float>(rings));
                verts.push_back(static_cast<float>(s) / static_cast<float>(segs));
            }
        }
        for (int r = 0; r < rings; ++r) {
            for (int s = 0; s < segs; ++s) {
                uint32_t a = static_cast<uint32_t>(r * (segs + 1) + s), b = a + 1, c = a + static_cast<uint32_t>(segs + 1), d = c + 1;
                idx.insert(idx.end(), {a, b, c, c, b, d});
            }
        }
        m_oceanIndexCount = static_cast<uint32_t>(idx.size());
        if (!m_gpu->createBuffer(verts.size() * sizeof(float), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false, m_oceanVb) ||
            !m_gpu->createBuffer(idx.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false, m_oceanIb)) return false;
        m_gpu->uploadBuffer(m_oceanVb, verts.data(), verts.size() * sizeof(float));
        m_gpu->uploadBuffer(m_oceanIb, idx.data(), idx.size() * sizeof(uint32_t));
    }
    // Quadtree: leaves of 128 m aligned with the samples of the fine height map.
    {
        const HeightField& fine = m_world->fine();
        const int leaves = 512;
        m_quadOriginX = fine.originX - kLeafSize * 208.0f;
        m_quadOriginZ = fine.originZ - kLeafSize * 208.0f;
        m_quadLevels.resize(kQuadLevels);
        QuadLevel& l0 = m_quadLevels[0];
        l0.size = leaves;
        l0.minH.assign(static_cast<size_t>(leaves) * leaves, 0.0f);
        l0.maxH.assign(static_cast<size_t>(leaves) * leaves, 0.0f);
        parallelFor(leaves, [&](int z0, int z1) {
            for (int iz = z0; iz < z1; ++iz) {
                for (int ix = 0; ix < leaves; ++ix) {
                    float lo = 1e9f, hi = -1e9f;
                    for (int sz = 0; sz <= 8; ++sz) {
                        for (int sx = 0; sx <= 8; ++sx) {
                            float h = m_world->height(m_quadOriginX + (static_cast<float>(ix) + static_cast<float>(sx) / 8.0f) * kLeafSize,
                                                      m_quadOriginZ + (static_cast<float>(iz) + static_cast<float>(sz) / 8.0f) * kLeafSize);
                            lo = minf(lo, h);
                            hi = maxf(hi, h);
                        }
                    }
                    l0.minH[static_cast<size_t>(iz) * leaves + static_cast<size_t>(ix)] = lo - 3.0f;
                    l0.maxH[static_cast<size_t>(iz) * leaves + static_cast<size_t>(ix)] = hi + 3.0f;
                }
            }
        });
        for (int l = 1; l < kQuadLevels; ++l) {
            QuadLevel& prev = m_quadLevels[static_cast<size_t>(l - 1)];
            QuadLevel& cur = m_quadLevels[static_cast<size_t>(l)];
            cur.size = prev.size / 2;
            cur.minH.resize(static_cast<size_t>(cur.size) * static_cast<size_t>(cur.size));
            cur.maxH.resize(static_cast<size_t>(cur.size) * static_cast<size_t>(cur.size));
            for (int z = 0; z < cur.size; ++z) {
                for (int x = 0; x < cur.size; ++x) {
                    float lo = 1e9f, hi = -1e9f;
                    for (int k = 0; k < 4; ++k) {
                        size_t i = static_cast<size_t>(z * 2 + (k >> 1)) * static_cast<size_t>(prev.size) + static_cast<size_t>(x * 2 + (k & 1));
                        lo = minf(lo, prev.minH[i]);
                        hi = maxf(hi, prev.maxH[i]);
                    }
                    cur.minH[static_cast<size_t>(z) * static_cast<size_t>(cur.size) + static_cast<size_t>(x)] = lo;
                    cur.maxH[static_cast<size_t>(z) * static_cast<size_t>(cur.size) + static_cast<size_t>(x)] = hi;
                }
            }
        }
    }
    return createSceneryGeometry();
}

uint32_t Renderer::selectNodes(TerrainNodeInstance* nodes, uint32_t capacity, Vec3 cam, const Frustum* frustum, float baseRange) const {
    uint32_t count = 0;
    float ranges[kQuadLevels];
    for (int l = 0; l < kQuadLevels; ++l) ranges[l] = baseRange * static_cast<float>(1 << l);
    struct Item { int level, ix, iz; };
    std::vector<Item> stack;
    int rootLevel = kQuadLevels - 1;
    int roots = m_quadLevels[static_cast<size_t>(rootLevel)].size;
    for (int z = 0; z < roots; ++z) for (int x = 0; x < roots; ++x) stack.push_back({rootLevel, x, z});
    while (!stack.empty()) {
        Item it = stack.back();
        stack.pop_back();
        const QuadLevel& ql = m_quadLevels[static_cast<size_t>(it.level)];
        size_t qi = static_cast<size_t>(it.iz) * static_cast<size_t>(ql.size) + static_cast<size_t>(it.ix);
        float hMax = ql.maxH[qi];
        if (hMax < -1.0f) continue; // entirely below the sea surface
        float size = kLeafSize * static_cast<float>(1 << it.level);
        Vec3 lo{m_quadOriginX + static_cast<float>(it.ix) * size, maxf(ql.minH[qi], 0.0f), m_quadOriginZ + static_cast<float>(it.iz) * size};
        Vec3 hi{lo.x + size, maxf(hMax, 0.0f), lo.z + size};
        if (frustum && !frustumIntersectsAabb(*frustum, lo - cam, hi - cam)) continue;
        bool leaf = it.level == 0;
        if (!leaf) {
            Vec3 nearest{clampf(cam.x, lo.x, hi.x), clampf(cam.y, lo.y, hi.y), clampf(cam.z, lo.z, hi.z)};
            if (distance(nearest, cam) >= ranges[it.level - 1]) leaf = true;
        }
        if (leaf) {
            if (count < capacity) nodes[count++] = {lo.x, lo.z, size, static_cast<float>(it.level)};
            continue;
        }
        for (int k = 0; k < 4; ++k) stack.push_back({it.level - 1, it.ix * 2 + (k & 1), it.iz * 2 + (k >> 1)});
    }
    return count;
}

void Renderer::selectTerrain(FrameContext& fc) {
    TerrainNodeInstance* nodes = static_cast<TerrainNodeInstance*>(fc.fr->terrainNodes.mapped);
    fc.terrainNodeCount = selectNodes(nodes, kMaxTerrainNodes - kMaxEnvNodes, fc.camPos, &fc.frustum, m_lodBaseRange);
    // A coarse selection without frustum culling for the environment cube.
    fc.envNodeFirst = fc.terrainNodeCount;
    fc.envNodeCount = selectNodes(nodes + fc.envNodeFirst, kMaxEnvNodes, fc.camPos, nullptr, kEnvLodRange);
    m_stats.terrainNodes = fc.terrainNodeCount;
}

// ---------------------------------------------------------------------------------------------------
// Frame constants
// ---------------------------------------------------------------------------------------------------
void Renderer::computeCascades(FrameContext& fc) {
    // Stabilized cascades: each one is a sphere around a slice of the view frustum, snapped to shadow texels.
    const float splits[5] = {fc.nearZ, 30.0f, 120.0f, 520.0f, 2400.0f};
    Vec3 L = sunDirection();
    Vec3 dir = -L; // direction the light travels
    Vec3 right = normalize(cross(Vec3{0.0f, 1.0f, 0.0f}, dir));
    Vec3 up = cross(dir, right);
    float tanY = std::tan(fc.fovY * 0.5f), tanX = tanY * fc.aspect;
    for (int c = 0; c < 4; ++c) {
        float n = splits[c], f = splits[c + 1];
        // Sphere through the eight corners of the slice, centered on the view axis.
        float k = 1.0f + tanX * tanX + tanY * tanY;
        float centerDist = minf(0.5f * (n + f) * k, f);
        float radius = std::sqrt(sqr(f - centerDist) + f * f * (tanX * tanX + tanY * tanY));
        radius = std::ceil(radius * 16.0f) / 16.0f;
        double texel = 2.0 * static_cast<double>(radius) / static_cast<double>(m_shadowRes);
        // Snap the center in light space using absolute world coordinates.
        double cx = static_cast<double>(fc.camPos.x) + static_cast<double>(fc.camFwd.x * centerDist);
        double cy = static_cast<double>(fc.camPos.y) + static_cast<double>(fc.camFwd.y * centerDist);
        double cz = static_cast<double>(fc.camPos.z) + static_cast<double>(fc.camFwd.z * centerDist);
        double lx = cx * static_cast<double>(right.x) + cy * static_cast<double>(right.y) + cz * static_cast<double>(right.z);
        double ly = cx * static_cast<double>(up.x) + cy * static_cast<double>(up.y) + cz * static_cast<double>(up.z);
        double lz = cx * static_cast<double>(dir.x) + cy * static_cast<double>(dir.y) + cz * static_cast<double>(dir.z);
        lx = std::floor(lx / texel) * texel;
        ly = std::floor(ly / texel) * texel;
        // Camera position in light space.
        double px = static_cast<double>(fc.camPos.x) * static_cast<double>(right.x) + static_cast<double>(fc.camPos.y) * static_cast<double>(right.y) + static_cast<double>(fc.camPos.z) * static_cast<double>(right.z);
        double py = static_cast<double>(fc.camPos.x) * static_cast<double>(up.x) + static_cast<double>(fc.camPos.y) * static_cast<double>(up.y) + static_cast<double>(fc.camPos.z) * static_cast<double>(up.z);
        double pz = static_cast<double>(fc.camPos.x) * static_cast<double>(dir.x) + static_cast<double>(fc.camPos.y) * static_cast<double>(dir.y) + static_cast<double>(fc.camPos.z) * static_cast<double>(dir.z);
        float ox = static_cast<float>(lx - px), oy = static_cast<float>(ly - py), oz = static_cast<float>(lz - pz); // center relative to the camera
        float back = radius + 700.0f; // casters this far toward the sun are still captured
        float depthRange = back + radius;
        // rel -> light clip: x = (dot(p, right) - ox) / r, y = (dot(p, up) - oy) / r, z = (dot(p, dir) - oz + back) / depthRange.
        Mat4 m;
        m.m[0] = right.x / radius; m.m[4] = right.y / radius; m.m[8] = right.z / radius; m.m[12] = -ox / radius;
        m.m[1] = up.x / radius;    m.m[5] = up.y / radius;    m.m[9] = up.z / radius;    m.m[13] = -oy / radius;
        m.m[2] = dir.x / depthRange; m.m[6] = dir.y / depthRange; m.m[10] = dir.z / depthRange; m.m[14] = (back - oz) / depthRange;
        m.m[3] = 0.0f; m.m[7] = 0.0f; m.m[11] = 0.0f; m.m[15] = 1.0f;
        fc.cascadeMat[c] = m;
        fc.cascadeRadius[c] = radius;
        fc.cascadeCenter[c] = right * ox + up * oy + dir * oz;
        fc.ubo.shadowMat[c] = m;
        fc.cascadeFar[c] = f;
    }
    fc.ubo.cascadeSplits = {splits[1], splits[2], splits[3], splits[4]};
    fc.ubo.shadowParams = {1.0f / static_cast<float>(kShadowAlloc), 4.0f, m_pipeShadowStatic ? 1.0f : 0.0f, static_cast<float>(m_shadowRes) / static_cast<float>(kShadowAlloc)};
}

void Renderer::buildFrameUbo(FrameContext& fc, const FrameInput& in) {
    const Sim* sim = in.sim;
    FrameUbo& u = fc.ubo;
    float w = static_cast<float>(m_gpu->swapExtent.width), h = static_cast<float>(m_gpu->swapExtent.height);
    fc.aspect = w / h;
    fc.fovY = in.camera.fovY;
    fc.nearZ = in.camera.nearZ;
    fc.camPos = in.camera.pos;
    fc.camFwd = rotate(in.camera.rot, Vec3{0.0f, 0.0f, -1.0f});
    fc.camUp = rotate(in.camera.rot, Vec3{0.0f, 1.0f, 0.0f});
    fc.camRight = rotate(in.camera.rot, Vec3{1.0f, 0.0f, 0.0f});
    Mat4 view = mat4LookDir(Vec3{0.0f, 0.0f, 0.0f}, fc.camFwd, fc.camUp);
    Mat4 proj = mat4PerspectiveReversedZ(fc.fovY, fc.aspect, fc.nearZ);
    fc.viewProj = proj * view;
    fc.frustum = frustumFromViewProj(fc.viewProj);
    fc.time = static_cast<float>(in.time);
    float simTime = sim ? sim->simTime + (in.alpha - 1.0f) * kPhysicsDt : 0.0f;
    fc.simTime = simTime;

    u.viewProj = fc.viewProj;
    u.invViewProj = inverse(fc.viewProj);
    if (!m_prevValid || in.cameraCut) {
        m_prevViewProj = fc.viewProj;
        m_prevCamPos = fc.camPos;
    }
    u.prevViewProj = m_prevViewProj;
    u.camPos = {fc.camPos, fc.time};
    u.prevCamPos = {m_prevCamPos, static_cast<float>(m_frameIndex % 1024)};
    u.camForward = {fc.camFwd, fc.nearZ};
    Vec3 sun = sunDirection();
    u.sunDir = {sun, 0.0f};
    u.sunColor = {4.9f, 4.0f, 2.85f, 1.0f};
    u.skyZenith = {0.150f, 0.300f, 0.640f, 0.0f};
    u.skyHorizon = {0.700f, 0.790f, 0.900f, 0.0f};
    u.groundColor = {0.105f, 0.105f, 0.080f, 0.0f};
    u.fogParams = {3.4e-5f, 1.0f / 1500.0f, 0.94f, 0.55f};
    u.viewport = {w, h, 1.0f / w, 1.0f / h};
    const HeightField& fine = m_world->fine();
    const HeightField& coarse = m_world->coarse();
    u.terrainFine = {fine.originX, fine.originZ, fine.extent(), static_cast<float>(fine.size)};
    u.terrainCoarse = {coarse.originX, coarse.originZ, coarse.extent(), static_cast<float>(coarse.size)};
    u.heightCode = {kHeightMin, kHeightRange, 0.0f, 0.0f};
    Vec3 wind = windVelocity();
    u.weatherParams = {wind.x * simTime, wind.z * simTime - kPatrolCenterNorth, 1.0f / kWeatherExtent, simTime};
    float steps = m_options.cloudLevel() >= 2 ? 96.0f : (m_options.cloudLevel() == 1 ? 64.0f : 40.0f);
    u.cloudParams = {kCloudBaseMin, kCloudTopMax, 0.03f, steps};
    u.windParams = {wind.x, wind.z, kWindSpeed, 0.0f};
    u.misc = {static_cast<float>(kEnvMips), m_pipeClouds ? 1.0f : 0.0f, static_cast<float>(m_options.quality), fc.aspect};
    for (int i = 0; i < 8; ++i) { u.lights[i] = {0, 0, 0, 0}; u.lightColors[i] = {0, 0, 0, 0}; }
    for (int i = 0; i < 24; ++i) { u.marks[i] = {0, 0, 0, 0}; u.markInfo[i] = {0, 0, 0, 0}; }
    for (int i = 0; i < 5; ++i) { u.occPos[i] = {0, 0, 0, 0}; u.occRight[i] = {1, 0, 0, 1}; u.occForward[i] = {0, 0, 1, 1}; }
    if (sim) {
        int li = 0;
        for (const LightFlash& lf : sim->lights) {
            if (!lf.active || li >= 8) continue;
            float k = 1.0f - saturate(lf.age / maxf(lf.life, 1e-3f));
            u.lights[li] = {lf.pos - fc.camPos, lf.radius};
            u.lightColors[li] = {lf.color * (k * k), 0.0f};
            ++li;
        }
        for (int i = 0; i < kMaxWorldMarks; ++i) {
            const WorldMark& m = sim->marks[static_cast<size_t>(i)];
            if (!m.active) continue;
            u.marks[i] = {m.pos, m.radius};
            u.markInfo[i] = {m.age, static_cast<float>(m.kind), 1.0f, 0.0f};
        }
        for (int i = 0; i < kMaxAircraft; ++i) {
            const Aircraft& a = sim->aircraft[static_cast<size_t>(i)];
            if (!a.active() || a.state == AircraftState::Falling) continue;
            Vec3 pos = lerp(a.prevPos, a.pos, in.alpha);
            Quat rot = nlerp(a.prevRot, a.rot, in.alpha);
            float ground = m_world->surfaceHeight(pos.x, pos.z);
            float strength = saturate(1.0f - (pos.y - ground - 1.0f) / 7.0f);
            if (strength <= 0.0f) continue;
            u.occPos[i] = {pos, strength};
            u.occRight[i] = {rotate(rot, Vec3{1.0f, 0.0f, 0.0f}), a.spec->wingSpan * 0.5f};
            u.occForward[i] = {rotate(rot, Vec3{0.0f, 0.0f, -1.0f}), a.spec->length * 0.5f};
        }
    }
    const std::vector<PavedRect>& paved = m_world->paved();
    for (int i = 0; i < 8; ++i) {
        if (i < static_cast<int>(paved.size())) {
            const PavedRect& p = paved[static_cast<size_t>(i)];
            u.paved[i] = {p.cx, p.cz, p.hx, p.hz};
            u.pavedInfo[i] = {static_cast<float>(p.kind), 1.0f, 0.0f, 0.0f};
        } else {
            u.paved[i] = {0, 0, 0, 0};
            u.pavedInfo[i] = {0, 0, 0, 0};
        }
    }
    for (int i = 0; i < 4; ++i) u.digitRects[i] = {m_digitRects[i][0], m_digitRects[i][1], m_digitRects[i][2], m_digitRects[i][3]};
    computeCascades(fc);
}

// ---------------------------------------------------------------------------------------------------
// Frame
// ---------------------------------------------------------------------------------------------------
bool Renderer::render(const FrameInput& in) {
    double cpu0 = nowSeconds();
    if (m_gpu->swapExtent.width == 0 || m_gpu->swapExtent.height == 0) return false;
    int slot = static_cast<int>(m_frameIndex % kFramesInFlight);
    FrameResources& fr = m_frames[static_cast<size_t>(slot)];
    vkWaitForFences(m_gpu->device, 1, &fr.fence, VK_TRUE, UINT64_MAX);
    // GPU timings of the frame that used this slot before.
    if (fr.queries && fr.queriesValid) {
        uint64_t ts[kGpuMarks] = {};
        if (vkGetQueryPoolResults(m_gpu->device, fr.queries, 0, kGpuMarks, sizeof(ts), ts, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
            for (int i = 0; i < 7; ++i) m_stats.gpuMs[i] = static_cast<float>(static_cast<double>(ts[i + 1] - ts[i]) * m_timestampPeriod * 1e-6);
            m_stats.gpuMs[7] = static_cast<float>(static_cast<double>(ts[7] - ts[0]) * m_timestampPeriod * 1e-6);
        }
    }
    uint32_t imageIndex = 0;
    VkResult acq = vkAcquireNextImageKHR(m_gpu->device, m_gpu->swapchain, UINT64_MAX, fr.acquired, VK_NULL_HANDLE, &imageIndex);
    if (acq == VK_ERROR_OUT_OF_DATE_KHR) {
        m_needsResize = true;
        return false;
    }
    if (acq == VK_SUBOPTIMAL_KHR) m_needsResize = true;
    else if (acq != VK_SUCCESS) {
        logError("Swapchain image acquisition failed (%s, code %d).", vkResultText(acq), static_cast<int>(acq));
        m_needsResize = true;
        return false;
    }
    vkResetFences(m_gpu->device, 1, &fr.fence);
    vkResetCommandBuffer(fr.cmd, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(fr.cmd, &bi);

    FrameContext fc;
    fc.fr = &fr;
    fc.cmd = fr.cmd;
    fc.slot = slot;
    fc.uboCursor = m_dynRegion * static_cast<size_t>(slot);
    fc.uboEnd = fc.uboCursor + m_dynRegion;
    fc.swapIndex = imageIndex;
    fc.sim = in.sim;
    fc.alpha = in.alpha;
    m_stats.drawCalls = 0;
    m_stats.triangles = 0;
    m_stats.shadowDraws = 0;
    if (fr.queries) vkCmdResetQueryPool(fr.cmd, fr.queries, 0, kGpuMarks);
    if (in.cameraCut) m_historyValid = false;

    buildFrameUbo(fc, in);
    selectTerrain(fc);
    gatherAircraft(fc, in);
    gatherTrees(fc);
    gatherParticles(fc, in);
    gatherDecals(fc, in);
    fc.uboMain = pushUbo(fc, &fc.ubo, sizeof(FrameUbo));

    gpuMark(fc, 0);
    passShadows(fc);
    gpuMark(fc, 1);
    passEnvironment(fc, in);
    gpuMark(fc, 2);
    passClouds(fc);
    gpuMark(fc, 3);
    passOpaque(fc, in);
    gpuMark(fc, 4);
    passTransparent(fc, in);
    gpuMark(fc, 5);
    passPost(fc, in);
    gpuMark(fc, 6);
    passUi(fc, in);
    gpuMark(fc, 7);

    // Capture: copy the finished swapchain image before it is presented.
    VkImage swapImage = m_gpu->swapImages[imageIndex];
    bool capture = !in.capturePath.empty() && m_gpu->swapCanReadBack;
    if (capture) {
        m_gpu->barrier(fr.cmd, swapImage, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 0, 1, 0, 1);
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {m_gpu->swapExtent.width, m_gpu->swapExtent.height, 1};
        vkCmdCopyImageToBuffer(fr.cmd, swapImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m_captureBuffer.buffer, 1, &region);
        m_gpu->barrier(fr.cmd, swapImage, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, 0, 1, 0, 1);
    } else {
        m_gpu->barrier(fr.cmd, swapImage, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, 0, 1, 0, 1);
    }
    vkEndCommandBuffer(fr.cmd);

    VkSemaphoreSubmitInfo waitInfo{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    waitInfo.semaphore = fr.acquired;
    waitInfo.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkSemaphore presentReady = m_gpu->swapPresentReady[imageIndex];
    VkSemaphoreSubmitInfo signalInfo{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    signalInfo.semaphore = presentReady;
    signalInfo.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkCommandBufferSubmitInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cbi.commandBuffer = fr.cmd;
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.waitSemaphoreInfoCount = 1;
    si.pWaitSemaphoreInfos = &waitInfo;
    si.commandBufferInfoCount = 1;
    si.pCommandBufferInfos = &cbi;
    si.signalSemaphoreInfoCount = 1;
    si.pSignalSemaphoreInfos = &signalInfo;
    VkResult sr = vkQueueSubmit2(m_gpu->queue, 1, &si, fr.fence);
    if (sr != VK_SUCCESS) {
        logError("Frame submission failed (%s, code %d).", vkResultText(sr), static_cast<int>(sr));
        return false;
    }
    fr.queriesValid = true;

    VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &presentReady;
    pi.swapchainCount = 1;
    pi.pSwapchains = &m_gpu->swapchain;
    pi.pImageIndices = &imageIndex;
    VkResult pr = vkQueuePresentKHR(m_gpu->queue, &pi);
    if (pr == VK_ERROR_OUT_OF_DATE_KHR || pr == VK_SUBOPTIMAL_KHR) m_needsResize = true;
    else if (pr != VK_SUCCESS) logError("Presentation failed (%s, code %d).", vkResultText(pr), static_cast<int>(pr));

    if (capture) {
        vkWaitForFences(m_gpu->device, 1, &fr.fence, VK_TRUE, UINT64_MAX);
        if (!writeCapture(in.capturePath)) logError("The capture could not be written: %s", in.capturePath.c_str());
    } else if (!in.capturePath.empty()) {
        logError("The swapchain does not allow read-back; capture skipped: %s", in.capturePath.c_str());
    }

    m_prevViewProj = fc.viewProj;
    m_prevCamPos = fc.camPos;
    m_prevValid = true;
    ++m_frameIndex;
    m_stats.cpuRenderMs = static_cast<float>((nowSeconds() - cpu0) * 1000.0);
    return true;
}

bool Renderer::writeCapture(const std::string& path) {
    uint32_t w = m_gpu->swapExtent.width, h = m_gpu->swapExtent.height;
    bool bgr = m_gpu->swapFormat == VK_FORMAT_B8G8R8A8_SRGB || m_gpu->swapFormat == VK_FORMAT_B8G8R8A8_UNORM;
    const uint8_t* src = static_cast<const uint8_t*>(m_captureBuffer.mapped);
    // 24-bit uncompressed BMP, bottom-up rows padded to four bytes.
    uint32_t rowBytes = (w * 3 + 3) & ~3u;
    uint32_t dataBytes = rowBytes * h;
    std::vector<uint8_t> file(54 + dataBytes, 0);
    auto put16 = [&](size_t o, uint32_t v) { file[o] = static_cast<uint8_t>(v); file[o + 1] = static_cast<uint8_t>(v >> 8); };
    auto put32 = [&](size_t o, uint32_t v) { put16(o, v & 0xFFFFu); put16(o + 2, v >> 16); };
    file[0] = 'B'; file[1] = 'M';
    put32(2, 54 + dataBytes);
    put32(10, 54);
    put32(14, 40);
    put32(18, w);
    put32(22, h);
    put16(26, 1);
    put16(28, 24);
    put32(34, dataBytes);
    put32(38, 2835);
    put32(42, 2835);
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* row = src + static_cast<size_t>(h - 1 - y) * w * 4;
        uint8_t* dst = file.data() + 54 + static_cast<size_t>(y) * rowBytes;
        for (uint32_t x = 0; x < w; ++x) {
            uint8_t c0 = row[x * 4 + 0], c1 = row[x * 4 + 1], c2 = row[x * 4 + 2];
            dst[x * 3 + 0] = bgr ? c0 : c2;
            dst[x * 3 + 1] = c1;
            dst[x * 3 + 2] = bgr ? c2 : c0;
        }
    }
    return writeFileBytes(path, file.data(), file.size());
}

// ---------------------------------------------------------------------------------------------------
// Scene passes implemented here: opaque world, tone mapping and UI
// ---------------------------------------------------------------------------------------------------
void Renderer::drawWorldGeometry(FrameContext& fc, uint32_t uboOffset, bool envCapture) {
    VkCommandBuffer cmd = fc.cmd;
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plGlobal, 0, 1, &m_setGlobal, 1, &uboOffset);
    const VkShaderStageFlags VF = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    // Terrain.
    uint32_t nodeCount = envCapture ? fc.envNodeCount : fc.terrainNodeCount;
    uint32_t nodeFirst = envCapture ? fc.envNodeFirst : 0;
    if (nodeCount > 0) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, envCapture ? m_pipeTerrainEnv : m_pipeTerrain);
        float params[4] = {envCapture ? kEnvLodRange : m_lodBaseRange, 0.0f, 0.0f, 0.0f};
        vkCmdPushConstants(cmd, m_plGlobal, VF, 0, sizeof(params), params);
        VkBuffer vbs[2] = {m_terrainVb.buffer, fc.fr->terrainNodes.buffer};
        VkDeviceSize offs[2] = {0, 0};
        vkCmdBindVertexBuffers(cmd, 0, 2, vbs, offs);
        vkCmdBindIndexBuffer(cmd, m_terrainIb.buffer, 0, VK_INDEX_TYPE_UINT32);
        vkCmdDrawIndexed(cmd, m_terrainIndexCount, nodeCount, 0, 0, nodeFirst);
        if (!envCapture) { m_stats.drawCalls++; m_stats.triangles += m_terrainIndexCount / 3 * fc.terrainNodeCount; }
    }
    if (!envCapture) {
        drawStatic(fc, m_pipeStatic, m_plGlobal, false, -1);
        drawTrees(fc, false, -1);
        drawAircraftList(fc, false, -1, false);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plGlobal, 0, 1, &m_setGlobal, 1, &uboOffset);
    }
    // Ocean.
    {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, envCapture ? m_pipeOceanEnv : m_pipeOcean);
        VkDeviceSize off = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &m_oceanVb.buffer, &off);
        vkCmdBindIndexBuffer(cmd, m_oceanIb.buffer, 0, VK_INDEX_TYPE_UINT32);
        vkCmdDrawIndexed(cmd, m_oceanIndexCount, 1, 0, 0, 0);
        if (!envCapture) { m_stats.drawCalls++; m_stats.triangles += m_oceanIndexCount / 3; }
    }
    // Sky.
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, envCapture ? m_pipeSkyEnv : m_pipeSky);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    if (!envCapture) m_stats.drawCalls++;
}

void Renderer::passOpaque(FrameContext& fc, const FrameInput& in) {
    VkCommandBuffer cmd = fc.cmd;
    uint32_t w = m_gpu->swapExtent.width, h = m_gpu->swapExtent.height;
    bool msaa = m_gpu->msaaSamples != VK_SAMPLE_COUNT_1_BIT;
    m_gpu->transition(cmd, m_sceneColor, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    m_gpu->transition(cmd, m_sceneDepth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo ca, da;
    if (msaa) {
        ca = colorAttachment(m_sceneMsaa.view, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_DONT_CARE, 0, 0, 0, 1);
        ca.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        ca.resolveImageView = m_sceneColor.view;
        ca.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        da = depthAttachment(m_sceneDepthMsaa.view, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_DONT_CARE, 0.0f);
        da.resolveMode = m_gpu->depthResolveMode;
        da.resolveImageView = m_sceneDepth.view;
        da.resolveImageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    } else {
        ca = colorAttachment(m_sceneColor.view, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, 0, 0, 0, 1);
        da = depthAttachment(m_sceneDepth.view, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, 0.0f);
    }
    beginPass(cmd, {ca}, &da, w, h);
    if (in.showWorld) drawWorldGeometry(fc, fc.uboMain, false);
    vkCmdEndRendering(cmd);
}

void Renderer::passUi(FrameContext& fc, const FrameInput& in) {
    VkCommandBuffer cmd = fc.cmd;
    uint32_t w = m_gpu->swapExtent.width, h = m_gpu->swapExtent.height;
    VkRenderingAttachmentInfo ca = colorAttachment(m_gpu->swapViews[fc.swapIndex], VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE, 0, 0, 0, 1);
    beginPass(cmd, {ca}, nullptr, w, h);
    if (in.ui && !in.ui->verts.empty()) {
        size_t count = std::min(in.ui->verts.size(), static_cast<size_t>(kMaxUiVertices));
        count -= count % 3;
        std::memcpy(fc.fr->ui.mapped, in.ui->verts.data(), count * sizeof(UiVertex));
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeUi);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plTex1, 0, 1, &m_setUi, 0, nullptr);
        float pc[4] = {2.0f / static_cast<float>(w), 2.0f / static_cast<float>(h), 0.0f, 0.0f};
        vkCmdPushConstants(cmd, m_plTex1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), pc);
        VkDeviceSize off = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &fc.fr->ui.buffer, &off);
        vkCmdDraw(cmd, static_cast<uint32_t>(count), 1, 0, 0);
        m_stats.drawCalls++;
    }
    vkCmdEndRendering(cmd);
}

} // namespace bw
