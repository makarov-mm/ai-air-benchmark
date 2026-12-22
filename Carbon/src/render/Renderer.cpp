#include "render/Renderer.h"
#include <cstring>
#include <cmath>
#include <algorithm>

namespace bw {

Renderer::~Renderer() = default;

bool Renderer::UploadMesh(VulkanContext& vk, const MeshData& src, GpuMesh& outMesh) {
    DestroyMesh(vk, outMesh);
    if (src.vertices.empty() || src.indices.empty()) return true;

    VkDeviceSize vbSize = static_cast<VkDeviceSize>(src.vertices.size() * sizeof(MeshVertex));
    VkDeviceSize ibSize = static_cast<VkDeviceSize>(src.indices.size() * sizeof(uint32_t));
    if (!vk.UploadStaticBuffer(src.vertices.data(), vbSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, outMesh.vertexBuffer)) {
        return false;
    }
    if (!vk.UploadStaticBuffer(src.indices.data(), ibSize, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, outMesh.indexBuffer)) {
        return false;
    }
    outMesh.indexCount = static_cast<uint32_t>(src.indices.size());
    outMesh.triangleCount = outMesh.indexCount / 3u;
    outMesh.boundingRadius = src.boundingRadius;
    return true;
}

void Renderer::DestroyMesh(VulkanContext& vk, GpuMesh& mesh) {
    vk.DestroyBuffer(mesh.vertexBuffer);
    vk.DestroyBuffer(mesh.indexBuffer);
    mesh.indexCount = 0;
    mesh.triangleCount = 0;
}

void Renderer::DrawMesh(VkCommandBuffer cmd, const GpuMesh& mesh) {
    if (mesh.indexCount == 0 || mesh.vertexBuffer.buffer == VK_NULL_HANDLE) return;
    VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &mesh.vertexBuffer.buffer, &offset);
    vkCmdBindIndexBuffer(cmd, mesh.indexBuffer.buffer, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(cmd, mesh.indexCount, 1, 0, 0, 0);
    m_lastDrawCalls++;
    m_lastVisibleTriangles += mesh.triangleCount;
}

bool Renderer::Initialize(
    VulkanContext& vk,
    const World& world,
    const std::string& shaderDir,
    std::string& outError) {
    m_shaderDir = shaderDir;

    // 1. Generate all procedural meshes, PBR textures & custom English font from seed 19440817
    GenerateAllProceduralAssets(world, m_cpuAssets);
    m_fontAtlas.Generate();

    // 2. Upload Aircraft, Debris, Weapon & World/Scenery GPU Meshes
    for (size_t i = 0; i < 3; ++i) {
        const auto& src = m_cpuAssets.aircraft[i];
        auto& dst = m_gpuAircraft[i];

        UploadMesh(vk, src.fuselageCore,    dst.fuselageCore);
        UploadMesh(vk, src.leftWingIntact,  dst.leftWingIntact);
        UploadMesh(vk, src.leftWingStump,   dst.leftWingStump);
        UploadMesh(vk, src.rightWingIntact, dst.rightWingIntact);
        UploadMesh(vk, src.rightWingStump,  dst.rightWingStump);
        UploadMesh(vk, src.tailIntact,      dst.tailIntact);
        UploadMesh(vk, src.tailStump,       dst.tailStump);

        auto upHinged = [&](const HingedPart& hp, GpuMesh& gm, Vec3& piv, Vec3& ax) {
            UploadMesh(vk, hp.mesh, gm);
            piv = hp.pivotLocal;
            ax = hp.axisLocal;
        };
        upHinged(src.leftAileron,    dst.leftAileron,    dst.leftAileronPivot,    dst.leftAileronAxis);
        upHinged(src.rightAileron,   dst.rightAileron,   dst.rightAileronPivot,   dst.rightAileronAxis);
        upHinged(src.leftFlap,       dst.leftFlap,       dst.leftFlapPivot,       dst.leftFlapAxis);
        upHinged(src.rightFlap,      dst.rightFlap,      dst.rightFlapPivot,      dst.rightFlapAxis);
        upHinged(src.elevator,       dst.elevator,       dst.elevatorPivot,       dst.elevatorAxis);
        upHinged(src.rudder,         dst.rudder,         dst.rudderPivot,         dst.rudderAxis);

        upHinged(src.leftGearStrut,  dst.leftGearStrut,  dst.leftGearStrutPivot,  dst.leftGearStrutAxis);
        upHinged(src.rightGearStrut, dst.rightGearStrut, dst.rightGearStrutPivot, dst.rightGearStrutAxis);
        upHinged(src.tailGearStrut,  dst.tailGearStrut,  dst.tailGearStrutPivot,  dst.tailGearStrutAxis);
        upHinged(src.leftGearDoor,   dst.leftGearDoor,   dst.leftGearDoorPivot,   dst.leftGearDoorAxis);
        upHinged(src.rightGearDoor,  dst.rightGearDoor,  dst.rightGearDoorPivot,  dst.rightGearDoorAxis);
        upHinged(src.leftWheel,      dst.leftWheel,      dst.leftWheelPivot,      dst.leftWheelAxis);
        upHinged(src.rightWheel,     dst.rightWheel,     dst.rightWheelPivot,     dst.rightWheelAxis);
        upHinged(src.tailWheel,      dst.tailWheel,      dst.tailWheelPivot,      dst.tailWheelAxis);

        dst.numProps = src.numProps;
        dst.propHubLocal = src.propHubLocal;
        UploadMesh(vk, src.propSpinner,         dst.propSpinner);
        UploadMesh(vk, src.propBladesLowRpm,    dst.propBladesLowRpm);
        UploadMesh(vk, src.propBlurDiskHighRpm, dst.propBlurDiskHighRpm);
        UploadMesh(vk, src.canopyGlass,         dst.canopyGlass);
        UploadMesh(vk, src.rocketRail,          dst.rocketRail);
        UploadMesh(vk, src.rocketBody,          dst.rocketBody);
        UploadMesh(vk, src.lod1Mesh,            dst.lod1Mesh);
        UploadMesh(vk, src.lod2Mesh,            dst.lod2Mesh);

        UploadMesh(vk, m_cpuAssets.detachedWingMesh[i], m_gpuDetachedWing[i]);
        UploadMesh(vk, m_cpuAssets.detachedTailMesh[i], m_gpuDetachedTail[i]);
    }

    UploadMesh(vk, m_cpuAssets.debrisCowlingPanel, m_gpuDebrisCowling);
    UploadMesh(vk, m_cpuAssets.debrisPropBlade,    m_gpuDebrisPropBlade);
    UploadMesh(vk, m_cpuAssets.debrisEngineBlock,  m_gpuDebrisEngineBlock);
    UploadMesh(vk, m_cpuAssets.debrisMetalShard,   m_gpuDebrisMetalShard);
    UploadMesh(vk, m_cpuAssets.activeRocketMesh,   m_gpuActiveRocket);
    UploadMesh(vk, m_cpuAssets.tracerBoltMesh,     m_gpuTracerBolt);

    UploadMesh(vk, m_cpuAssets.terrainMesh,        m_gpuTerrain);
    UploadMesh(vk, m_cpuAssets.runwayOverlayMesh,  m_gpuRunway);
    UploadMesh(vk, m_cpuAssets.oceanGridMesh,      m_gpuOcean);
    UploadMesh(vk, m_cpuAssets.windsockPoleMesh,   m_gpuWindsockPole);
    UploadMesh(vk, m_cpuAssets.windsockConeMesh,   m_gpuWindsockCone);
    UploadMesh(vk, m_cpuAssets.treeMesh,           m_gpuTree);
    for (size_t s = 0; s < 16; ++s) {
        UploadMesh(vk, m_cpuAssets.sceneryMeshes[s], m_gpuScenery[s]);
    }

    // 3. Upload Procedural Mipmapped PBR Textures & Custom Font Atlas
    const auto& tex = m_cpuAssets.textures;
    if (!vk.UploadTexture2DWithMipmaps(tex.albedoSrgb.pixels.data(), tex.albedoSrgb.width, tex.albedoSrgb.height, VK_FORMAT_R8G8B8A8_SRGB, m_albedoTex) ||
        !vk.UploadTexture2DWithMipmaps(tex.normalLinear.pixels.data(), tex.normalLinear.width, tex.normalLinear.height, VK_FORMAT_R8G8B8A8_UNORM, m_normalTex) ||
        !vk.UploadTexture2DWithMipmaps(tex.metallicRoughnessAo.pixels.data(), tex.metallicRoughnessAo.width, tex.metallicRoughnessAo.height, VK_FORMAT_R8G8B8A8_UNORM, m_pbrTex) ||
        !vk.UploadTexture2DWithMipmaps(m_fontAtlas.GetRgbaPixels().data(), FontAtlas::kAtlasWidth, FontAtlas::kAtlasHeight, VK_FORMAT_R8G8B8A8_UNORM, m_fontTex)) {
        outError = "Failed to upload procedural textures to Vulkan GPU memory.";
        return false;
    }

    // Free large CPU staging pixel arrays now that GPU mipmapped images live in VRAM
    m_cpuAssets.textures.albedoSrgb.pixels.clear();
    m_cpuAssets.textures.albedoSrgb.pixels.shrink_to_fit();
    m_cpuAssets.textures.normalLinear.pixels.clear();
    m_cpuAssets.textures.normalLinear.pixels.shrink_to_fit();
    m_cpuAssets.textures.metallicRoughnessAo.pixels.clear();
    m_cpuAssets.textures.metallicRoughnessAo.pixels.shrink_to_fit();

    // 4. Create Samplers
    VkDevice dev = vk.GetDevice();
    {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(vk.GetPhysicalDevice(), &props);
        VkPhysicalDeviceFeatures feats{};
        vkGetPhysicalDeviceFeatures(vk.GetPhysicalDevice(), &feats);

        VkSamplerCreateInfo sInfo{};
        sInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sInfo.magFilter = VK_FILTER_LINEAR;
        sInfo.minFilter = VK_FILTER_LINEAR;
        sInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sInfo.maxLod = 14.0f;
        sInfo.anisotropyEnable = feats.samplerAnisotropy;
        sInfo.maxAnisotropy = feats.samplerAnisotropy ? std::min(16.0f, props.limits.maxSamplerAnisotropy) : 1.0f;
        vkCreateSampler(dev, &sInfo, nullptr, &m_linearAnisoSampler);

        sInfo.anisotropyEnable = VK_FALSE;
        sInfo.maxAnisotropy = 1.0f;
        vkCreateSampler(dev, &sInfo, nullptr, &m_linearClampSampler);

        sInfo.maxLod = static_cast<float>(kCubemapMips);
        vkCreateSampler(dev, &sInfo, nullptr, &m_cubemapSampler);

        VkSamplerCreateInfo shInfo{};
        shInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        shInfo.magFilter = VK_FILTER_LINEAR;
        shInfo.minFilter = VK_FILTER_LINEAR;
        shInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        shInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        shInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        shInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        shInfo.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
        shInfo.compareEnable = VK_TRUE;
        shInfo.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        vkCreateSampler(dev, &shInfo, nullptr, &m_shadowCompareSampler);
    }

    // 5. Create Per-Frame Persistent Uniform & Dynamic Vertex Ring Buffers
    const VkMemoryPropertyFlags hostVisCoh = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (uint32_t f = 0; f < VulkanContext::kFramesInFlight; ++f) {
        auto& fb = m_frameBuffers[f];
        vk.CreateBuffer(sizeof(SceneUboData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, hostVisCoh, fb.mainSceneUbo, true);
        for (int c = 0; c < 6; ++c) {
            vk.CreateBuffer(sizeof(SceneUboData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, hostVisCoh, fb.cubeSceneUbos[c], true);
        }
        vk.CreateBuffer(sizeof(DecalUboData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, hostVisCoh, fb.decalUbo, true);
        vk.CreateBuffer(kMaxParticleVertices * sizeof(ParticleVertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, hostVisCoh, fb.particleVb, true);
        vk.CreateBuffer(kMaxUiVertices * sizeof(UiVertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, hostVisCoh, fb.uiVb, true);
    }

    // 6. Create Shadow Cascades, Dynamic Environment Cubemap & Resolution Render Targets
    if (!CreateShadowResources(vk, outError)) return false;
    if (!CreateCubemapResources(vk, outError)) return false;
    if (!CreateRenderTargetsAndFramebuffers(vk, outError)) return false;
    if (!CreateDescriptorLayoutsAndSets(vk, outError)) return false;
    if (!CreatePipelines(vk, shaderDir, outError)) return false;

    m_scratchUiVerts.reserve(kMaxUiVertices);
    m_scratchAlphaParticles.reserve(kMaxParticleVertices);
    m_scratchAdditiveParticles.reserve(kMaxParticleVertices);

    return true;
}

bool Renderer::CreateShadowResources(VulkanContext& vk, std::string& outError) {
    DestroyShadowResources(vk);
    VkDevice dev = vk.GetDevice();
    uint32_t res = m_quality.shadowMapResolution;

    if (!vk.CreateImage(res, res, 1, 3, 0, VK_FORMAT_D32_SFLOAT,
                        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_VIEW_TYPE_2D_ARRAY, m_shadowCascadeArray)) {
        outError = "Failed to create 3-cascade shadow map depth array.";
        return false;
    }

    VkAttachmentDescription depthAtt{};
    depthAtt.format = VK_FORMAT_D32_SFLOAT;
    depthAtt.samples = VK_SAMPLE_COUNT_1_BIT;
    depthAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depthAtt.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depthAtt.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAtt.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depthAtt.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkAttachmentReference depthRef{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.pDepthStencilAttachment = &depthRef;

    VkSubpassDependency deps[2] = {};
    deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    deps[0].dstSubpass = 0;
    deps[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    deps[0].dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    deps[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    deps[0].dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    deps[1].srcSubpass = 0;
    deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    deps[1].srcStageMask = VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    deps[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    deps[1].srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    deps[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

    VkRenderPassCreateInfo rpInfo{};
    rpInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    rpInfo.attachmentCount = 1;
    rpInfo.pAttachments = &depthAtt;
    rpInfo.subpassCount = 1;
    rpInfo.pSubpasses = &subpass;
    rpInfo.dependencyCount = 2;
    rpInfo.pDependencies = deps;
    if (vkCreateRenderPass(dev, &rpInfo, nullptr, &m_shadowRenderPass) != VK_SUCCESS) {
        outError = "Failed to create shadow map VkRenderPass.";
        return false;
    }

    for (uint32_t c = 0; c < 3; ++c) {
        VkImageViewCreateInfo iv{};
        iv.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        iv.image = m_shadowCascadeArray.image;
        iv.viewType = VK_IMAGE_VIEW_TYPE_2D;
        iv.format = VK_FORMAT_D32_SFLOAT;
        iv.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, c, 1};
        vkCreateImageView(dev, &iv, nullptr, &m_shadowCascadeViews[c]);

        VkFramebufferCreateInfo fb{};
        fb.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fb.renderPass = m_shadowRenderPass;
        fb.attachmentCount = 1;
        fb.pAttachments = &m_shadowCascadeViews[c];
        fb.width = res;
        fb.height = res;
        fb.layers = 1;
        vkCreateFramebuffer(dev, &fb, nullptr, &m_shadowFramebuffers[c]);
    }
    return true;
}

void Renderer::DestroyShadowResources(VulkanContext& vk) {
    VkDevice dev = vk.GetDevice();
    if (dev == VK_NULL_HANDLE) return;
    for (int c = 0; c < 3; ++c) {
        if (m_shadowFramebuffers[c]) { vkDestroyFramebuffer(dev, m_shadowFramebuffers[c], nullptr); m_shadowFramebuffers[c] = VK_NULL_HANDLE; }
        if (m_shadowCascadeViews[c]) { vkDestroyImageView(dev, m_shadowCascadeViews[c], nullptr); m_shadowCascadeViews[c] = VK_NULL_HANDLE; }
    }
    if (m_shadowRenderPass) { vkDestroyRenderPass(dev, m_shadowRenderPass, nullptr); m_shadowRenderPass = VK_NULL_HANDLE; }
    vk.DestroyImage(m_shadowCascadeArray);
}

bool Renderer::CreateCubemapResources(VulkanContext& vk, std::string& outError) {
    DestroyCubemapResources(vk);
    VkDevice dev = vk.GetDevice();

    if (!vk.CreateImage(kCubemapSize, kCubemapSize, kCubemapMips, 6, VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT,
                        VK_FORMAT_R16G16B16A16_SFLOAT,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_CUBE, m_envCubemap)) {
        outError = "Failed to create dynamic environment cubemap.";
        return false;
    }

    if (!vk.CreateImage(kCubemapSize, kCubemapSize, 1, 1, 0, VK_FORMAT_D32_SFLOAT,
                        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                        VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_VIEW_TYPE_2D, m_envCubeDepth)) {
        outError = "Failed to create cubemap depth buffer.";
        return false;
    }

    // Initialize all 6 faces & mip levels to SHADER_READ_ONLY_OPTIMAL immediately
    VkCommandBuffer cmd = vk.BeginOneTimeCommands();
    vk.CmdTransitionImage(cmd, m_envCubemap.image, VK_IMAGE_ASPECT_COLOR_BIT,
                          VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                          0, VK_ACCESS_SHADER_READ_BIT,
                          VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                          0, kCubemapMips, 0, 6);
    vk.EndOneTimeCommands(cmd);
    m_cubemapInitializedLayout = true;

    VkAttachmentDescription atts[2] = {};
    atts[0].format = VK_FORMAT_R16G16B16A16_SFLOAT;
    atts[0].samples = VK_SAMPLE_COUNT_1_BIT;
    atts[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    atts[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    atts[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    atts[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    atts[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    atts[0].finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL; // Ready to blit roughness mips!

    atts[1].format = VK_FORMAT_D32_SFLOAT;
    atts[1].samples = VK_SAMPLE_COUNT_1_BIT;
    atts[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    atts[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    atts[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    atts[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    atts[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    atts[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference depRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &colRef;
    sub.pDepthStencilAttachment = &depRef;

    VkRenderPassCreateInfo rp{};
    rp.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    rp.attachmentCount = 2;
    rp.pAttachments = atts;
    rp.subpassCount = 1;
    rp.pSubpasses = &sub;
    if (vkCreateRenderPass(dev, &rp, nullptr, &m_cubemapRenderPass) != VK_SUCCESS) {
        outError = "Failed to create cubemap VkRenderPass.";
        return false;
    }

    for (uint32_t face = 0; face < 6; ++face) {
        VkImageViewCreateInfo iv{};
        iv.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        iv.image = m_envCubemap.image;
        iv.viewType = VK_IMAGE_VIEW_TYPE_2D;
        iv.format = VK_FORMAT_R16G16B16A16_SFLOAT;
        iv.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, face, 1};
        vkCreateImageView(dev, &iv, nullptr, &m_cubemapFaceViews[face]);

        VkImageView fbAtts[2] = {m_cubemapFaceViews[face], m_envCubeDepth.view};
        VkFramebufferCreateInfo fb{};
        fb.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fb.renderPass = m_cubemapRenderPass;
        fb.attachmentCount = 2;
        fb.pAttachments = fbAtts;
        fb.width = kCubemapSize;
        fb.height = kCubemapSize;
        fb.layers = 1;
        vkCreateFramebuffer(dev, &fb, nullptr, &m_cubemapFramebuffers[face]);
    }
    return true;
}

void Renderer::DestroyCubemapResources(VulkanContext& vk) {
    VkDevice dev = vk.GetDevice();
    if (dev == VK_NULL_HANDLE) return;
    for (int f = 0; f < 6; ++f) {
        if (m_cubemapFramebuffers[f]) { vkDestroyFramebuffer(dev, m_cubemapFramebuffers[f], nullptr); m_cubemapFramebuffers[f] = VK_NULL_HANDLE; }
        if (m_cubemapFaceViews[f]) { vkDestroyImageView(dev, m_cubemapFaceViews[f], nullptr); m_cubemapFaceViews[f] = VK_NULL_HANDLE; }
    }
    if (m_cubemapRenderPass) { vkDestroyRenderPass(dev, m_cubemapRenderPass, nullptr); m_cubemapRenderPass = VK_NULL_HANDLE; }
    vk.DestroyImage(m_envCubemap);
    vk.DestroyImage(m_envCubeDepth);
}

bool Renderer::CreateRenderTargetsAndFramebuffers(VulkanContext& vk, std::string& outError) {
    DestroyRenderTargetsAndFramebuffers(vk);
    VkExtent2D ext = vk.GetSwapchainExtent();
    if (ext.width == 0 || ext.height == 0) return true;

    VkDevice dev = vk.GetDevice();
    uint32_t w = ext.width;
    uint32_t h = ext.height;
    uint32_t halfW = std::max(1u, w / 2u);
    uint32_t halfH = std::max(1u, h / 2u);
    uint32_t quarterW = std::max(1u, w / 4u);
    uint32_t quarterH = std::max(1u, h / 4u);

    if (!vk.CreateImage(w, h, 1, 1, 0, VK_FORMAT_R16G16B16A16_SFLOAT,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D, m_hdrColor) ||
        !vk.CreateImage(w, h, 1, 1, 0, VK_FORMAT_D32_SFLOAT,
                        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                        VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_VIEW_TYPE_2D, m_hdrDepth) ||
        !vk.CreateImage(w, h, 1, 1, 0, VK_FORMAT_D32_SFLOAT,
                        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_VIEW_TYPE_2D, m_opaqueDepthCopy) ||
        !vk.CreateImage(halfW, halfH, 1, 1, 0, VK_FORMAT_R16G16B16A16_SFLOAT,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D, m_cloudHalf[0]) ||
        !vk.CreateImage(halfW, halfH, 1, 1, 0, VK_FORMAT_R16G16B16A16_SFLOAT,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D, m_cloudHalf[1]) ||
        !vk.CreateImage(quarterW, quarterH, 1, 1, 0, VK_FORMAT_R16G16B16A16_SFLOAT,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D, m_bloomA) ||
        !vk.CreateImage(quarterW, quarterH, 1, 1, 0, VK_FORMAT_R16G16B16A16_SFLOAT,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D, m_bloomB)) {
        outError = "Failed to allocate HDR, Reversed-Z depth, volumetric cloud, or bloom targets.";
        return false;
    }

    // Initialize temporal cloud history & opaqueDepthCopy to SHADER_READ_ONLY_OPTIMAL
    {
        VkCommandBuffer cmd = vk.BeginOneTimeCommands();
        vk.CmdTransitionImage(cmd, m_cloudHalf[0].image, VK_IMAGE_ASPECT_COLOR_BIT,
                              VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                              0, VK_ACCESS_SHADER_READ_BIT,
                              VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        vk.CmdTransitionImage(cmd, m_cloudHalf[1].image, VK_IMAGE_ASPECT_COLOR_BIT,
                              VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                              0, VK_ACCESS_SHADER_READ_BIT,
                              VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        vk.CmdTransitionImage(cmd, m_opaqueDepthCopy.image, VK_IMAGE_ASPECT_DEPTH_BIT,
                              VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                              0, VK_ACCESS_SHADER_READ_BIT,
                              VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        vk.EndOneTimeCommands(cmd);
    }
    m_cloudHistoryInitialized = true;
    m_resetTemporalHistory = true;

    // 1. HDR Opaque RenderPass (Clears HDR Color & Reversed-Z Depth; leaves Depth in TRANSFER_SRC_OPTIMAL for copy!)
    if (m_hdrOpaqueRenderPass == VK_NULL_HANDLE) {
        VkAttachmentDescription atts[2] = {};
        atts[0].format = VK_FORMAT_R16G16B16A16_SFLOAT;
        atts[0].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        atts[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        atts[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        atts[1].format = VK_FORMAT_D32_SFLOAT;
        atts[1].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        atts[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        atts[1].finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;

        VkAttachmentReference colRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference depRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments = &colRef;
        sub.pDepthStencilAttachment = &depRef;

        VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 2, atts, 1, &sub, 0, nullptr};
        vkCreateRenderPass(dev, &rp, nullptr, &m_hdrOpaqueRenderPass);
    }

    // 2. HDR Load RenderPass (Loads existing HDR Color + Reversed-Z Depth for Ocean, Cloud Upsample & Transparents; ends in SHADER_READ_ONLY_OPTIMAL!)
    if (m_hdrLoadRenderPass == VK_NULL_HANDLE) {
        VkAttachmentDescription atts[2] = {};
        atts[0].format = VK_FORMAT_R16G16B16A16_SFLOAT;
        atts[0].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        atts[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        atts[0].initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        atts[0].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        atts[1].format = VK_FORMAT_D32_SFLOAT;
        atts[1].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[1].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        atts[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        atts[1].initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        atts[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        VkAttachmentReference colRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference depRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments = &colRef;
        sub.pDepthStencilAttachment = &depRef;

        VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 2, atts, 1, &sub, 0, nullptr};
        vkCreateRenderPass(dev, &rp, nullptr, &m_hdrLoadRenderPass);
    }

    // 3. Single-Color-Attachment Offscreen RenderPasses (Half-Res Clouds & Quarter-Res Bloom -> finalLayout SHADER_READ_ONLY_OPTIMAL)
    auto createSingleColorPass = [&](VkFormat fmt, VkAttachmentLoadOp loadOp, VkImageLayout initLayout, VkImageLayout finalLayout, VkRenderPass& outPass) {
        if (outPass != VK_NULL_HANDLE) return;
        VkAttachmentDescription att{};
        att.format = fmt;
        att.samples = VK_SAMPLE_COUNT_1_BIT;
        att.loadOp = loadOp;
        att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        att.initialLayout = initLayout;
        att.finalLayout = finalLayout;

        VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments = &ref;

        VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 1, &att, 1, &sub, 0, nullptr};
        vkCreateRenderPass(dev, &rp, nullptr, &outPass);
    };

    createSingleColorPass(VK_FORMAT_R16G16B16A16_SFLOAT, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                          VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, m_cloudHalfRenderPass);
    createSingleColorPass(VK_FORMAT_R16G16B16A16_SFLOAT, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                          VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, m_bloomRenderPass);

    if (m_swapchainRenderPass != VK_NULL_HANDLE) {
        vkDestroyRenderPass(dev, m_swapchainRenderPass, nullptr);
        m_swapchainRenderPass = VK_NULL_HANDLE;
    }
    createSingleColorPass(vk.GetSwapchainFormat(), VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                          VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, m_swapchainRenderPass);

    // Framebuffers
    {
        VkImageView fbAtts[2] = {m_hdrColor.view, m_hdrDepth.view};
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, m_hdrOpaqueRenderPass, 2, fbAtts, w, h, 1};
        vkCreateFramebuffer(dev, &fb, nullptr, &m_hdrOpaqueFramebuffer);

        fb.renderPass = m_hdrLoadRenderPass;
        vkCreateFramebuffer(dev, &fb, nullptr, &m_hdrLoadFramebuffer);
    }

    for (int i = 0; i < 2; ++i) {
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, m_cloudHalfRenderPass, 1, &m_cloudHalf[i].view, halfW, halfH, 1};
        vkCreateFramebuffer(dev, &fb, nullptr, &m_cloudHalfFramebuffers[i]);
    }
    {
        VkFramebufferCreateInfo fbA{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, m_bloomRenderPass, 1, &m_bloomA.view, quarterW, quarterH, 1};
        vkCreateFramebuffer(dev, &fbA, nullptr, &m_bloomFramebufferA);
        VkFramebufferCreateInfo fbB{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, m_bloomRenderPass, 1, &m_bloomB.view, quarterW, quarterH, 1};
        vkCreateFramebuffer(dev, &fbB, nullptr, &m_bloomFramebufferB);
    }

    const auto& scViews = vk.GetSwapchainImageViews();
    m_swapchainFramebuffers.resize(scViews.size(), VK_NULL_HANDLE);
    for (size_t i = 0; i < scViews.size(); ++i) {
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, m_swapchainRenderPass, 1, &scViews[i], w, h, 1};
        vkCreateFramebuffer(dev, &fb, nullptr, &m_swapchainFramebuffers[i]);
    }

    if (m_descriptorPool != VK_NULL_HANDLE) {
        UpdateResolutionDescriptorSets(vk);
    }
    return true;
}

void Renderer::DestroyRenderTargetsAndFramebuffers(VulkanContext& vk) {
    VkDevice dev = vk.GetDevice();
    if (dev == VK_NULL_HANDLE) return;

    for (VkFramebuffer fb : m_swapchainFramebuffers) {
        if (fb) vkDestroyFramebuffer(dev, fb, nullptr);
    }
    m_swapchainFramebuffers.clear();

    if (m_hdrOpaqueFramebuffer) { vkDestroyFramebuffer(dev, m_hdrOpaqueFramebuffer, nullptr); m_hdrOpaqueFramebuffer = VK_NULL_HANDLE; }
    if (m_hdrLoadFramebuffer)   { vkDestroyFramebuffer(dev, m_hdrLoadFramebuffer, nullptr);   m_hdrLoadFramebuffer = VK_NULL_HANDLE; }
    for (int i = 0; i < 2; ++i) {
        if (m_cloudHalfFramebuffers[i]) { vkDestroyFramebuffer(dev, m_cloudHalfFramebuffers[i], nullptr); m_cloudHalfFramebuffers[i] = VK_NULL_HANDLE; }
    }
    if (m_bloomFramebufferA) { vkDestroyFramebuffer(dev, m_bloomFramebufferA, nullptr); m_bloomFramebufferA = VK_NULL_HANDLE; }
    if (m_bloomFramebufferB) { vkDestroyFramebuffer(dev, m_bloomFramebufferB, nullptr); m_bloomFramebufferB = VK_NULL_HANDLE; }

    vk.DestroyImage(m_hdrColor);
    vk.DestroyImage(m_hdrDepth);
    vk.DestroyImage(m_opaqueDepthCopy);
    vk.DestroyImage(m_cloudHalf[0]);
    vk.DestroyImage(m_cloudHalf[1]);
    vk.DestroyImage(m_bloomA);
    vk.DestroyImage(m_bloomB);
}

bool Renderer::CreateDescriptorLayoutsAndSets(VulkanContext& vk, std::string& outError) {
    VkDevice dev = vk.GetDevice();

    // Set 0: SceneUBO (0), Albedo (1), Normal (2), PBR (3), ShadowArray (4), EnvCubemap (5), DecalUBO (6)
    {
        VkDescriptorSetLayoutBinding b[7] = {};
        b[0] = {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,         1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        b[1] = {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        b[2] = {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        b[3] = {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        b[4] = {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        b[5] = {5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        b[6] = {6, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,         1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};

        VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 7, b};
        vkCreateDescriptorSetLayout(dev, &info, nullptr, &m_sceneSetLayout);
    }

    // Set 1 (Ocean / Clouds / Particles): binding 0 = OpaqueDepth, binding 1 = CloudTex
    {
        VkDescriptorSetLayoutBinding b[2] = {};
        b[0] = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        b[1] = {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 2, b};
        vkCreateDescriptorSetLayout(dev, &info, nullptr, &m_depthCloudSetLayout);
    }

    // Single Texture Set (Bloom & UI Font)
    {
        VkDescriptorSetLayoutBinding b = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &b};
        vkCreateDescriptorSetLayout(dev, &info, nullptr, &m_singleTexSetLayout);
    }

    // Tonemap Set (HDR + Bloom + OpaqueDepth)
    {
        VkDescriptorSetLayoutBinding b[3] = {};
        b[0] = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        b[1] = {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        b[2] = {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 3, b};
        vkCreateDescriptorSetLayout(dev, &info, nullptr, &m_tonemapSetLayout);
    }

    // Descriptor Pool
    VkDescriptorPoolSize poolSizes[2] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,         64},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 160}
    };
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = 48;
    poolInfo.poolSizeCount = 2;
    poolInfo.pPoolSizes = poolSizes;
    if (vkCreateDescriptorPool(dev, &poolInfo, nullptr, &m_descriptorPool) != VK_SUCCESS) {
        outError = "Failed to create VkDescriptorPool.";
        return false;
    }

    auto allocSet = [&](VkDescriptorSetLayout layout, VkDescriptorSet& outSet) {
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, m_descriptorPool, 1, &layout};
        vkAllocateDescriptorSets(dev, &ai, &outSet);
    };

    for (uint32_t f = 0; f < VulkanContext::kFramesInFlight; ++f) {
        allocSet(m_sceneSetLayout, m_mainSceneSets[f]);
        for (int c = 0; c < 6; ++c) {
            allocSet(m_sceneSetLayout, m_cubeSceneSets[f][c]);
        }
    }
    allocSet(m_depthCloudSetLayout, m_oceanDepthSet);
    allocSet(m_depthCloudSetLayout, m_cloudMarchSets[0]);
    allocSet(m_depthCloudSetLayout, m_cloudMarchSets[1]);
    allocSet(m_depthCloudSetLayout, m_cloudCompositeSets[0]);
    allocSet(m_depthCloudSetLayout, m_cloudCompositeSets[1]);
    allocSet(m_singleTexSetLayout,  m_bloomExtractSet);
    allocSet(m_singleTexSetLayout,  m_bloomBlurSet);
    allocSet(m_tonemapSetLayout,    m_tonemapSet);
    allocSet(m_singleTexSetLayout,  m_uiFontSet);

    // Write Font Set
    {
        VkDescriptorImageInfo fontImg{m_linearClampSampler, m_fontTex.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_uiFontSet, 0, 0, 1,
                               VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &fontImg, nullptr, nullptr};
        vkUpdateDescriptorSets(dev, 1, &w, 0, nullptr);
    }

    UpdateResolutionDescriptorSets(vk);
    return true;
}

void Renderer::UpdateResolutionDescriptorSets(VulkanContext& vk) {
    VkDevice dev = vk.GetDevice();

    // Update Scene Sets (including refreshed shadow cascade view if shadow quality changed)
    auto writeSceneSet = [&](VkDescriptorSet set, const GpuBuffer& sceneUbo, const GpuBuffer& decalUbo) {
        VkDescriptorBufferInfo bScene{sceneUbo.buffer, 0, sizeof(SceneUboData)};
        VkDescriptorBufferInfo bDecal{decalUbo.buffer, 0, sizeof(DecalUboData)};
        VkDescriptorImageInfo iAlbedo{m_linearAnisoSampler, m_albedoTex.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo iNormal{m_linearAnisoSampler, m_normalTex.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo iPbr   {m_linearAnisoSampler, m_pbrTex.view,    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo iShadow{m_shadowCompareSampler, m_shadowCascadeArray.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo iCube  {m_cubemapSampler,       m_envCubemap.view,         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};

        VkWriteDescriptorSet writes[7] = {};
        writes[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,         nullptr, &bScene, nullptr};
        writes[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &iAlbedo, nullptr, nullptr};
        writes[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &iNormal, nullptr, nullptr};
        writes[3] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 3, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &iPbr,    nullptr, nullptr};
        writes[4] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 4, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &iShadow, nullptr, nullptr};
        writes[5] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 5, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &iCube,   nullptr, nullptr};
        writes[6] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 6, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,         nullptr, &bDecal, nullptr};
        vkUpdateDescriptorSets(dev, 7, writes, 0, nullptr);
    };

    for (uint32_t f = 0; f < VulkanContext::kFramesInFlight; ++f) {
        writeSceneSet(m_mainSceneSets[f], m_frameBuffers[f].mainSceneUbo, m_frameBuffers[f].decalUbo);
        for (int c = 0; c < 6; ++c) {
            writeSceneSet(m_cubeSceneSets[f][c], m_frameBuffers[f].cubeSceneUbos[c], m_frameBuffers[f].decalUbo);
        }
    }

    if (m_hdrColor.view == VK_NULL_HANDLE) return;

    VkDescriptorImageInfo iDepthCopy{m_linearClampSampler, m_opaqueDepthCopy.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkDescriptorImageInfo iCloud0   {m_linearClampSampler, m_cloudHalf[0].view,    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkDescriptorImageInfo iCloud1   {m_linearClampSampler, m_cloudHalf[1].view,    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkDescriptorImageInfo iHdr      {m_linearClampSampler, m_hdrColor.view,        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkDescriptorImageInfo iBloomA   {m_linearClampSampler, m_bloomA.view,          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkDescriptorImageInfo iBloomB   {m_linearClampSampler, m_bloomB.view,          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};

    auto writeDepthCloud = [&](VkDescriptorSet set, const VkDescriptorImageInfo& img1) {
        VkWriteDescriptorSet w[2] = {};
        w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &iDepthCopy, nullptr, nullptr};
        w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &img1,       nullptr, nullptr};
        vkUpdateDescriptorSets(dev, 2, w, 0, nullptr);
    };

    writeDepthCloud(m_oceanDepthSet, iCloud0);
    // When marching into cloudHalf[0], sample history from cloudHalf[1], and vice versa!
    writeDepthCloud(m_cloudMarchSets[0], iCloud1);
    writeDepthCloud(m_cloudMarchSets[1], iCloud0);
    writeDepthCloud(m_cloudCompositeSets[0], iCloud0);
    writeDepthCloud(m_cloudCompositeSets[1], iCloud1);

    {
        VkWriteDescriptorSet w[2] = {};
        w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_bloomExtractSet, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &iHdr,    nullptr, nullptr};
        w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_bloomBlurSet,    0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &iBloomA, nullptr, nullptr};
        vkUpdateDescriptorSets(dev, 2, w, 0, nullptr);
    }

    {
        VkWriteDescriptorSet w[3] = {};
        w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_tonemapSet, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &iHdr,       nullptr, nullptr};
        w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_tonemapSet, 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &iBloomB,    nullptr, nullptr};
        w[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_tonemapSet, 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &iDepthCopy, nullptr, nullptr};
        vkUpdateDescriptorSets(dev, 3, w, 0, nullptr);
    }
}

bool Renderer::CreatePipelines(VulkanContext& vk, const std::string& shaderDir, std::string& outError) {
    DestroyPipelines(vk);
    VkDevice dev = vk.GetDevice();

    auto loadMod = [&](const char* file) -> VkShaderModule {
        return vk.LoadShaderModuleFromFile(shaderDir + "/" + file);
    };

    VkShaderModule modShadowVert = loadMod("shadow.vert.spv");
    VkShaderModule modSkyVert    = loadMod("sky.vert.spv");
    VkShaderModule modSkyFrag    = loadMod("sky.frag.spv");
    VkShaderModule modPbrVert    = loadMod("pbr.vert.spv");
    VkShaderModule modPbrFrag    = loadMod("pbr.frag.spv");
    VkShaderModule modOceanVert  = loadMod("ocean.vert.spv");
    VkShaderModule modOceanFrag  = loadMod("ocean.frag.spv");
    VkShaderModule modCloudsFrag = loadMod("clouds.frag.spv");
    VkShaderModule modCloudComp  = loadMod("cloud_composite.frag.spv");
    VkShaderModule modPartVert   = loadMod("particle.vert.spv");
    VkShaderModule modPartFrag   = loadMod("particle.frag.spv");
    VkShaderModule modBloomFrag  = loadMod("bloom.frag.spv");
    VkShaderModule modToneFrag   = loadMod("tonemap.frag.spv");
    VkShaderModule modUiVert     = loadMod("ui.vert.spv");
    VkShaderModule modUiFrag     = loadMod("ui.frag.spv");

    if (!modShadowVert || !modSkyVert || !modSkyFrag || !modPbrVert || !modPbrFrag ||
        !modOceanVert || !modOceanFrag || !modCloudsFrag || !modCloudComp ||
        !modPartVert || !modPartFrag || !modBloomFrag || !modToneFrag || !modUiVert || !modUiFrag) {
        outError = "Failed to load one or more compiled SPIR-V shaders from \"" + shaderDir + "\".";
        return false;
    }

    // Pipeline Layouts
    auto makeLayout = [&](const VkDescriptorSetLayout* setLayouts, uint32_t setCount, uint32_t pushBytes, VkShaderStageFlags pushStages, VkPipelineLayout& outLayout) {
        VkPushConstantRange pcr{pushStages, 0, pushBytes};
        VkPipelineLayoutCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        info.setLayoutCount = setCount;
        info.pSetLayouts = setLayouts;
        if (pushBytes > 0) {
            info.pushConstantRangeCount = 1;
            info.pPushConstantRanges = &pcr;
        }
        vkCreatePipelineLayout(dev, &info, nullptr, &outLayout);
    };

    makeLayout(nullptr, 0, sizeof(ShadowPushData), VK_SHADER_STAGE_VERTEX_BIT, m_shadowPipelineLayout);
    makeLayout(&m_sceneSetLayout, 1, sizeof(ObjectPushData), VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, m_pbrPipelineLayout);

    VkDescriptorSetLayout twoSets[2] = {m_sceneSetLayout, m_depthCloudSetLayout};
    makeLayout(twoSets, 2, 0, 0, m_oceanPipelineLayout);
    makeLayout(twoSets, 2, 0, 0, m_cloudPipelineLayout);
    makeLayout(twoSets, 2, 0, 0, m_particlePipelineLayout);

    makeLayout(&m_singleTexSetLayout, 1, sizeof(Vec4), VK_SHADER_STAGE_FRAGMENT_BIT, m_bloomPipelineLayout);
    makeLayout(&m_tonemapSetLayout,   1, sizeof(Vec4) * 2, VK_SHADER_STAGE_FRAGMENT_BIT, m_tonemapPipelineLayout);
    makeLayout(&m_singleTexSetLayout, 1, sizeof(Vec4), VK_SHADER_STAGE_VERTEX_BIT, m_uiPipelineLayout);

    // Vertex Input Descriptions
    VkVertexInputBindingDescription meshBind{0, sizeof(MeshVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription meshAttrs[6] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(MeshVertex, pos)},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(MeshVertex, normal)},
        {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(MeshVertex, tangent)},
        {3, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(MeshVertex, uv)},
        {4, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(MeshVertex, color)},
        {5, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(MeshVertex, pbr)}
    };
    VkPipelineVertexInputStateCreateInfo meshVi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0, 1, &meshBind, 6, meshAttrs};
    VkPipelineVertexInputStateCreateInfo emptyVi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0, 0, nullptr, 0, nullptr};

    VkVertexInputBindingDescription partBind{0, sizeof(ParticleVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription partAttrs[4] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(ParticleVertex, worldPos)},
        {1, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(ParticleVertex, uv)},
        {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(ParticleVertex, color)},
        {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(ParticleVertex, params)}
    };
    VkPipelineVertexInputStateCreateInfo partVi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0, 1, &partBind, 4, partAttrs};

    VkVertexInputBindingDescription uiBind{0, sizeof(UiVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription uiAttrs[3] = {
        {0, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(UiVertex, posPx)},
        {1, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(UiVertex, uv)},
        {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(UiVertex, color)}
    };
    VkPipelineVertexInputStateCreateInfo uiVi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0, 1, &uiBind, 3, uiAttrs};

    // Shared dynamic viewport + scissor pipeline helper
    VkDynamicState dynStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynInfo{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, 2, dynStates};
    VkPipelineViewportStateCreateInfo vpState{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, nullptr, 0, 1, nullptr, 1, nullptr};
    VkPipelineInputAssemblyStateCreateInfo iaTri{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE};
    VkPipelineMultisampleStateCreateInfo msState{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, nullptr, 0, VK_SAMPLE_COUNT_1_BIT, VK_FALSE, 1.0f, nullptr, VK_FALSE, VK_FALSE};

    enum class BlendMode { Opaque, StandardAlpha, Additive, CloudPremul };

    auto createPipe = [&](VkShaderModule vs, VkShaderModule fs,
                          const VkPipelineVertexInputStateCreateInfo& vi,
                          VkCullModeFlags cullMode,
                          bool depthTest, bool depthWrite, VkCompareOp depthOp,
                          bool depthBias,
                          BlendMode blendMode,
                          VkRenderPass pass,
                          VkPipelineLayout layout,
                          bool hasColorAttachment,
                          VkPipeline& outPipe) {
        VkPipelineShaderStageCreateInfo stages[2] = {};
        uint32_t stageCount = 1;
        stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", nullptr};
        if (fs != VK_NULL_HANDLE) {
            stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", nullptr};
            stageCount = 2;
        }

        VkPipelineRasterizationStateCreateInfo rast{};
        rast.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rast.polygonMode = VK_POLYGON_MODE_FILL;
        rast.cullMode = cullMode;
        // Projection flips Y (m[5] = -f) for Vulkan top-down clip space, preserving standard right-handed CCW front faces!
        rast.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rast.lineWidth = 1.0f;
        if (depthBias) {
            rast.depthBiasEnable = VK_TRUE;
            rast.depthBiasConstantFactor = 1.5f;
            rast.depthBiasSlopeFactor = 1.75f;
        }

        VkPipelineDepthStencilStateCreateInfo ds{};
        ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        ds.depthTestEnable = depthTest ? VK_TRUE : VK_FALSE;
        ds.depthWriteEnable = depthWrite ? VK_TRUE : VK_FALSE;
        ds.depthCompareOp = depthOp;

        VkPipelineColorBlendAttachmentState cbAtt{};
        cbAtt.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        if (blendMode == BlendMode::StandardAlpha) {
            cbAtt.blendEnable = VK_TRUE;
            cbAtt.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            cbAtt.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            cbAtt.colorBlendOp = VK_BLEND_OP_ADD;
            cbAtt.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            cbAtt.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            cbAtt.alphaBlendOp = VK_BLEND_OP_ADD;
        } else if (blendMode == BlendMode::Additive) {
            cbAtt.blendEnable = VK_TRUE;
            cbAtt.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            cbAtt.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
            cbAtt.colorBlendOp = VK_BLEND_OP_ADD;
            cbAtt.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
            cbAtt.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            cbAtt.alphaBlendOp = VK_BLEND_OP_ADD;
        } else if (blendMode == BlendMode::CloudPremul) {
            // outCloud = (scatteredLightRgb, transmittance) -> dst = scatteredLight + dst * transmittance!
            cbAtt.blendEnable = VK_TRUE;
            cbAtt.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
            cbAtt.dstColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            cbAtt.colorBlendOp = VK_BLEND_OP_ADD;
            cbAtt.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
            cbAtt.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            cbAtt.alphaBlendOp = VK_BLEND_OP_ADD;
        }

        VkPipelineColorBlendStateCreateInfo cb{};
        cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        cb.attachmentCount = hasColorAttachment ? 1u : 0u;
        cb.pAttachments = hasColorAttachment ? &cbAtt : nullptr;

        VkGraphicsPipelineCreateInfo gp{};
        gp.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        gp.stageCount = stageCount;
        gp.pStages = stages;
        gp.pVertexInputState = &vi;
        gp.pInputAssemblyState = &iaTri;
        gp.pViewportState = &vpState;
        gp.pRasterizationState = &rast;
        gp.pMultisampleState = &msState;
        gp.pDepthStencilState = &ds;
        gp.pColorBlendState = &cb;
        gp.pDynamicState = &dynInfo;
        gp.layout = layout;
        gp.renderPass = pass;
        gp.subpass = 0;

        vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gp, nullptr, &outPipe);
    };

    // Shadow Map Pipeline (standard [0,1] depth LESS_OR_EQUAL + slope depth bias)
    createPipe(modShadowVert, VK_NULL_HANDLE, meshVi, VK_CULL_MODE_NONE,
               true, true, VK_COMPARE_OP_LESS_OR_EQUAL, true, BlendMode::Opaque,
               m_shadowRenderPass, m_shadowPipelineLayout, false, m_shadowPipeline);

    // Sky & Cubemap Pipelines (Reversed-Z GREATER_OR_EQUAL!)
    createPipe(modSkyVert, modSkyFrag, emptyVi, VK_CULL_MODE_NONE,
               false, false, VK_COMPARE_OP_ALWAYS, false, BlendMode::Opaque,
               m_hdrOpaqueRenderPass, m_pbrPipelineLayout, true, m_skyPipeline);
    createPipe(modSkyVert, modSkyFrag, emptyVi, VK_CULL_MODE_NONE,
               false, false, VK_COMPARE_OP_ALWAYS, false, BlendMode::Opaque,
               m_cubemapRenderPass, m_pbrPipelineLayout, true, m_skyCubePipeline);

    // PBR Opaque, Double-Sided (for thin open debris/windsock/doors), Cubemap & Transparent Canopy/PropDisk
    createPipe(modPbrVert, modPbrFrag, meshVi, VK_CULL_MODE_BACK_BIT,
               true, true, VK_COMPARE_OP_GREATER_OR_EQUAL, false, BlendMode::Opaque,
               m_hdrOpaqueRenderPass, m_pbrPipelineLayout, true, m_pbrOpaquePipeline);
    createPipe(modPbrVert, modPbrFrag, meshVi, VK_CULL_MODE_BACK_BIT,
               true, true, VK_COMPARE_OP_GREATER_OR_EQUAL, false, BlendMode::Opaque,
               m_cubemapRenderPass, m_pbrPipelineLayout, true, m_pbrCubePipeline);
    createPipe(modPbrVert, modPbrFrag, meshVi, VK_CULL_MODE_NONE,
               true, true, VK_COMPARE_OP_GREATER_OR_EQUAL, false, BlendMode::Opaque,
               m_hdrOpaqueRenderPass, m_pbrPipelineLayout, true, m_pbrDoubleSidedPipeline);
    createPipe(modPbrVert, modPbrFrag, meshVi, VK_CULL_MODE_NONE,
               true, false, VK_COMPARE_OP_GREATER_OR_EQUAL, false, BlendMode::StandardAlpha,
               m_hdrLoadRenderPass, m_pbrPipelineLayout, true, m_pbrAlphaPipeline);

    // Ocean Water Pipeline (Reversed-Z depth test + write, soft shoreline alpha blend!)
    createPipe(modOceanVert, modOceanFrag, meshVi, VK_CULL_MODE_BACK_BIT,
               true, true, VK_COMPARE_OP_GREATER_OR_EQUAL, false, BlendMode::StandardAlpha,
               m_hdrLoadRenderPass, m_oceanPipelineLayout, true, m_oceanPipeline);

    // Volumetric 3D Cloud Half-Res Raymarch & Bilateral Upsample Composite
    createPipe(modSkyVert, modCloudsFrag, emptyVi, VK_CULL_MODE_NONE,
               false, false, VK_COMPARE_OP_ALWAYS, false, BlendMode::Opaque,
               m_cloudHalfRenderPass, m_cloudPipelineLayout, true, m_cloudMarchPipeline);
    createPipe(modSkyVert, modCloudComp, emptyVi, VK_CULL_MODE_NONE,
               false, false, VK_COMPARE_OP_ALWAYS, false, BlendMode::CloudPremul,
               m_hdrLoadRenderPass, m_cloudPipelineLayout, true, m_cloudCompositePipeline);

    // World-space Soft Particles (Alpha & Additive Fire/Sparks)
    createPipe(modPartVert, modPartFrag, partVi, VK_CULL_MODE_NONE,
               true, false, VK_COMPARE_OP_GREATER_OR_EQUAL, false, BlendMode::StandardAlpha,
               m_hdrLoadRenderPass, m_particlePipelineLayout, true, m_particleAlphaPipeline);
    createPipe(modPartVert, modPartFrag, partVi, VK_CULL_MODE_NONE,
               true, false, VK_COMPARE_OP_GREATER_OR_EQUAL, false, BlendMode::Additive,
               m_hdrLoadRenderPass, m_particlePipelineLayout, true, m_particleAdditivePipeline);

    // Bloom, Tonemap & 2D HUD Pipelines
    createPipe(modSkyVert, modBloomFrag, emptyVi, VK_CULL_MODE_NONE,
               false, false, VK_COMPARE_OP_ALWAYS, false, BlendMode::Opaque,
               m_bloomRenderPass, m_bloomPipelineLayout, true, m_bloomPipeline);
    createPipe(modSkyVert, modToneFrag, emptyVi, VK_CULL_MODE_NONE,
               false, false, VK_COMPARE_OP_ALWAYS, false, BlendMode::Opaque,
               m_swapchainRenderPass, m_tonemapPipelineLayout, true, m_tonemapPipeline);
    createPipe(modUiVert, modUiFrag, uiVi, VK_CULL_MODE_NONE,
               false, false, VK_COMPARE_OP_ALWAYS, false, BlendMode::StandardAlpha,
               m_swapchainRenderPass, m_uiPipelineLayout, true, m_uiPipeline);

    // Destroy temporary shader modules
    for (VkShaderModule mod : {modShadowVert, modSkyVert, modSkyFrag, modPbrVert, modPbrFrag,
                               modOceanVert, modOceanFrag, modCloudsFrag, modCloudComp,
                               modPartVert, modPartFrag, modBloomFrag, modToneFrag, modUiVert, modUiFrag}) {
        vkDestroyShaderModule(dev, mod, nullptr);
    }

    return m_tonemapPipeline != VK_NULL_HANDLE && m_uiPipeline != VK_NULL_HANDLE;
}

void Renderer::DestroyPipelines(VulkanContext& vk) {
    VkDevice dev = vk.GetDevice();
    if (dev == VK_NULL_HANDLE) return;

    auto dp = [&](VkPipeline& p) { if (p) { vkDestroyPipeline(dev, p, nullptr); p = VK_NULL_HANDLE; } };
    dp(m_shadowPipeline);
    dp(m_skyPipeline);
    dp(m_skyCubePipeline);
    dp(m_pbrOpaquePipeline);
    dp(m_pbrCubePipeline);
    dp(m_pbrDoubleSidedPipeline);
    dp(m_pbrAlphaPipeline);
    dp(m_oceanPipeline);
    dp(m_cloudMarchPipeline);
    dp(m_cloudCompositePipeline);
    dp(m_particleAlphaPipeline);
    dp(m_particleAdditivePipeline);
    dp(m_bloomPipeline);
    dp(m_tonemapPipeline);
    dp(m_uiPipeline);

    auto dl = [&](VkPipelineLayout& l) { if (l) { vkDestroyPipelineLayout(dev, l, nullptr); l = VK_NULL_HANDLE; } };
    dl(m_shadowPipelineLayout);
    dl(m_pbrPipelineLayout);
    dl(m_oceanPipelineLayout);
    dl(m_cloudPipelineLayout);
    dl(m_particlePipelineLayout);
    dl(m_bloomPipelineLayout);
    dl(m_tonemapPipelineLayout);
    dl(m_uiPipelineLayout);
}

bool Renderer::OnResize(VulkanContext& vk, std::string& outError) {
    if (!CreateRenderTargetsAndFramebuffers(vk, outError)) return false;
    // Recreate swapchain pipelines if swapchain format changed
    if (!CreatePipelines(vk, m_shaderDir, outError)) return false;
    return true;
}

void Renderer::CycleQualityPreset(VulkanContext& vk) {
    m_quality.preset = (m_quality.preset + 1) % 3;
    if (m_quality.preset == 0) {
        m_quality.shadowMapResolution = 1024;
        m_quality.cloudRaymarchSteps = 20;
        m_quality.dynamicCubemapUpdates = false;
    } else if (m_quality.preset == 1) {
        m_quality.shadowMapResolution = 1536;
        m_quality.cloudRaymarchSteps = 28;
        m_quality.dynamicCubemapUpdates = true;
    } else {
        m_quality.shadowMapResolution = 2048;
        m_quality.cloudRaymarchSteps = 36;
        m_quality.dynamicCubemapUpdates = true;
    }

    vkDeviceWaitIdle(vk.GetDevice());
    std::string err;
    CreateShadowResources(vk, err);
    UpdateResolutionDescriptorSets(vk);
    m_forceFullCubemapRefresh = true;
}

void Renderer::ComputeStabilizedShadowCascades(const CameraSystem& cam, float aspect, Mat4 outLightVP[3]) {
    (void)aspect;
    const Vec3 sunDir = World::GetSunDirection(); // Points TO the sun
    const Vec3 upHint = (std::fabs(sunDir.y) < 0.95f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{0.0f, 0.0f, 1.0f};

    // Three bounding spheres centered slightly ahead of camera along view direction, snapped to shadow texels!
    const float cascadeRadii[3]    = {  34.0f,  230.0f, 1850.0f};
    const float cascadeFwdShift[3] = {  12.0f,  110.0f,  850.0f};
    const float shadowMapRes = static_cast<float>(m_quality.shadowMapResolution);

    for (int c = 0; c < 3; ++c) {
        float radius = cascadeRadii[c];
        Vec3 centerWorld = cam.GetPosition() + cam.GetForward() * cascadeFwdShift[c];

        // Light view matrix centered at origin first so we can snap world center in light texel space!
        Mat4 lightRot = Mat4::LookAtRH(sunDir * 3200.0f, {0.0f, 0.0f, 0.0f}, upHint);
        Vec3 centerLight = lightRot.TransformPoint(centerWorld);

        float worldUnitsPerTexel = (radius * 2.0f) / shadowMapRes;
        centerLight.x = std::floor(centerLight.x / worldUnitsPerTexel) * worldUnitsPerTexel;
        centerLight.y = std::floor(centerLight.y / worldUnitsPerTexel) * worldUnitsPerTexel;

        Mat4 ortho = Mat4::OrthoVulkanZeroToOne(
            centerLight.x - radius, centerLight.x + radius,
            centerLight.y - radius, centerLight.y + radius,
            100.0f, 6400.0f);
        outLightVP[c] = ortho * lightRot;
    }
}

void Renderer::RecordCubemapFaceUpdate(
    VulkanContext& vk,
    VkCommandBuffer cmd,
    uint32_t frameIdx,
    int faceIdx,
    const GameSim& sim) {
    // Standard Vulkan cubemap face directions (+X, -X, +Y, -Y, +Z, -Z)
    static const Vec3 kFaceDirs[6] = {
        { 1.0f,  0.0f,  0.0f}, // +X
        {-1.0f,  0.0f,  0.0f}, // -X
        { 0.0f,  1.0f,  0.0f}, // +Y
        { 0.0f, -1.0f,  0.0f}, // -Y
        { 0.0f,  0.0f,  1.0f}, // +Z
        { 0.0f,  0.0f, -1.0f}  // -Z
    };
    static const Vec3 kFaceUps[6] = {
        {0.0f, -1.0f,  0.0f},
        {0.0f, -1.0f,  0.0f},
        {0.0f,  0.0f,  1.0f},
        {0.0f,  0.0f, -1.0f},
        {0.0f, -1.0f,  0.0f},
        {0.0f, -1.0f,  0.0f}
    };

    const AircraftState& player = sim.GetPlayer();
    Vec3 probePos = player.InterpolatedPosition(sim.GetInterpAlpha()) + Vec3{0.0f, 1.5f, 0.0f};

    // Note: Because PerspectiveVulkanReversedZ already negates Y (m[5] = -f), pass upright +Y up vectors for standard cube face mapping!
    static const Vec3 kVulkanCubeUps[6] = {
        {0.0f, 1.0f,  0.0f},
        {0.0f, 1.0f,  0.0f},
        {0.0f, 0.0f, -1.0f},
        {0.0f, 0.0f,  1.0f},
        {0.0f, 1.0f,  0.0f},
        {0.0f, 1.0f,  0.0f}
    };
    (void)kFaceUps;

    Mat4 faceView = Mat4::LookAtRH(probePos, probePos + kFaceDirs[faceIdx], kVulkanCubeUps[faceIdx]);
    Mat4 faceProj = Mat4::PerspectiveVulkanReversedZ(90.0f * kDegToRad, 1.0f, 2.0f, 45000.0f);

    SceneUboData cubeUbo{};
    std::memcpy(&cubeUbo, m_frameBuffers[frameIdx].mainSceneUbo.mapped, sizeof(SceneUboData));
    cubeUbo.view = faceView;
    cubeUbo.proj = faceProj;
    cubeUbo.viewProj = faceProj * faceView;
    cubeUbo.invViewProj = cubeUbo.viewProj.Inverted();
    cubeUbo.cameraPosTime = {probePos.x, probePos.y, probePos.z, sim.GetSimTimeSec()};
    cubeUbo.shadowSplits.w = 0.0f; // Skip CSM lookup inside reflection probe
    std::memcpy(m_frameBuffers[frameIdx].cubeSceneUbos[faceIdx].mapped, &cubeUbo, sizeof(SceneUboData));

    VkClearValue clears[2] = {};
    clears[0].color = {{0.35f, 0.50f, 0.72f, 1.0f}};
    clears[1].depthStencil = {0.0f, 0}; // Reversed-Z clear = 0.0!

    VkRenderPassBeginInfo rpBegin{};
    rpBegin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    rpBegin.renderPass = m_cubemapRenderPass;
    rpBegin.framebuffer = m_cubemapFramebuffers[faceIdx];
    rpBegin.renderArea = {{0, 0}, {kCubemapSize, kCubemapSize}};
    rpBegin.clearValueCount = 2;
    rpBegin.pClearValues = clears;
    vkCmdBeginRenderPass(cmd, &rpBegin, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport vp{0.0f, 0.0f, static_cast<float>(kCubemapSize), static_cast<float>(kCubemapSize), 0.0f, 1.0f};
    VkRect2D sc{{0, 0}, {kCubemapSize, kCubemapSize}};
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &sc);

    VkDescriptorSet cubeSet = m_cubeSceneSets[frameIdx][faceIdx];
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pbrPipelineLayout, 0, 1, &cubeSet, 0, nullptr);

    // Draw procedural sky + sea horizon bounce
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_skyCubePipeline);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    m_lastDrawCalls++;

    // Draw terrain & islands into cubemap (excluding player aircraft & HUD as required!)
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pbrCubePipeline);
    ObjectPushData pc{};
    pc.model = Mat4::Identity();
    pc.tintAndMode = {1.0f, 1.0f, 1.0f, 1.0f};
    pc.customParams = {0.0f, 0.0f, 0.0f, 0.0f};
    vkCmdPushConstants(cmd, m_pbrPipelineLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
    DrawMesh(cmd, m_gpuTerrain);
    DrawMesh(cmd, m_gpuRunway);

    // Nearby airfield/harbor landmarks so hangars & tower reflect on polished wings during takeoff!
    for (const auto& obj : sim.GetWorld().GetScenery()) {
        if ((obj.position - probePos).LengthSq() > 1800.0f * 1800.0f) continue;
        pc.model = Mat4::Translation(obj.position) * obj.orientation.ToMat4();
        vkCmdPushConstants(cmd, m_pbrPipelineLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
        DrawMesh(cmd, m_gpuScenery[static_cast<size_t>(obj.kind)]);
    }

    vkCmdEndRenderPass(cmd);

    // Generate roughness-prefiltered mip pyramid for this cubemap face (mips 1..kCubemapMips-1)
    int32_t mipW = static_cast<int32_t>(kCubemapSize);
    int32_t mipH = static_cast<int32_t>(kCubemapSize);
    for (uint32_t mip = 1; mip < kCubemapMips; ++mip) {
        vk.CmdTransitionImage(cmd, m_envCubemap.image, VK_IMAGE_ASPECT_COLOR_BIT,
                              VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                              0, VK_ACCESS_TRANSFER_WRITE_BIT,
                              VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                              VK_PIPELINE_STAGE_TRANSFER_BIT,
                              mip, 1, static_cast<uint32_t>(faceIdx), 1);

        VkImageBlit blit{};
        blit.srcOffsets[0] = {0, 0, 0};
        blit.srcOffsets[1] = {mipW, mipH, 1};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip - 1, static_cast<uint32_t>(faceIdx), 1};
        blit.dstOffsets[0] = {0, 0, 0};
        blit.dstOffsets[1] = {std::max(1, mipW / 2), std::max(1, mipH / 2), 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, static_cast<uint32_t>(faceIdx), 1};
        vkCmdBlitImage(cmd, m_envCubemap.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       m_envCubemap.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);

        vk.CmdTransitionImage(cmd, m_envCubemap.image, VK_IMAGE_ASPECT_COLOR_BIT,
                              VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                              VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT,
                              VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                              mip - 1, 1, static_cast<uint32_t>(faceIdx), 1);

        if (mip + 1 < kCubemapMips) {
            vk.CmdTransitionImage(cmd, m_envCubemap.image, VK_IMAGE_ASPECT_COLOR_BIT,
                                  VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                  VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                                  VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                  mip, 1, static_cast<uint32_t>(faceIdx), 1);
        } else {
            vk.CmdTransitionImage(cmd, m_envCubemap.image, VK_IMAGE_ASPECT_COLOR_BIT,
                                  VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                  VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                                  VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                  mip, 1, static_cast<uint32_t>(faceIdx), 1);
        }
        mipW = std::max(1, mipW / 2);
        mipH = std::max(1, mipH / 2);
    }
}

void Renderer::DrawArticulatedAircraft(
    VkCommandBuffer cmd,
    VkPipelineLayout layout,
    bool isShadowPass,
    const Mat4& shadowVP,
    const AircraftState& ac,
    float interpAlpha,
    const Vec3& camPos,
    int decalStart,
    int decalCount,
    bool transparentPassOnly) {
    if (!ac.active) return;

    Vec3 pos = ac.InterpolatedPosition(interpAlpha);
    Quat rot = ac.InterpolatedOrientation(interpAlpha);
    Mat4 baseModel = Mat4::Translation(pos) * rot.ToMat4();
    float distCam = (pos - camPos).Length();

    const GpuAircraftMeshes& gm = m_gpuAircraft[static_cast<size_t>(ac.type)];

    auto emitPart = [&](const GpuMesh& mesh, const Mat4& partModel, float alphaMul = 1.0f, float propAngle = 0.0f, bool allowDecals = false) {
        if (mesh.indexCount == 0) return;
        if (isShadowPass) {
            ShadowPushData sp{partModel, shadowVP};
            vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(sp), &sp);
        } else {
            ObjectPushData op{};
            op.model = partModel;
            op.tintAndMode = {1.0f, 1.0f, 1.0f, alphaMul};
            op.customParams = {
                1.0f,
                propAngle,
                allowDecals ? static_cast<float>(decalStart) : 0.0f,
                allowDecals ? static_cast<float>(decalCount) : 0.0f
            };
            vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(op), &op);
        }
        DrawMesh(cmd, mesh);
    };

    if (transparentPassOnly) {
        if (distCam > 650.0f) return;
        // Curved transparent canopy glass
        emitPart(gm.canopyGlass, baseModel, 1.0f, 0.0f, false);

        // High-RPM translucent swept propeller disk (blended smoothly above 850 RPM!)
        for (int p = 0; p < gm.numProps; ++p) {
            float rpm = ac.engines[p].rpm;
            float diskAlpha = SmoothStep(650.0f, 1350.0f, rpm);
            if (diskAlpha > 0.02f) {
                Mat4 propMat = baseModel * Mat4::Translation(gm.propHubLocal[p]);
                emitPart(gm.propBlurDiskHighRpm, propMat, diskAlpha, ac.engines[p].propAngleRad, false);
            }
        }
        return;
    }

    // Distance LOD selection (only when airframe is intact!)
    bool intactAirframe = !ac.leftWingDetached && !ac.rightWingDetached && !ac.tailDetached;
    if (intactAirframe && !ac.isPlayer) {
        if (distCam > 950.0f) {
            emitPart(gm.lod2Mesh, baseModel);
            return;
        }
        if (distCam > 280.0f) {
            emitPart(gm.lod1Mesh, baseModel);
            return;
        }
    }

    // Full LOD0 Articulated Aircraft:
    emitPart(gm.fuselageCore, baseModel, 1.0f, 0.0f, true);
    emitPart(ac.leftWingDetached  ? gm.leftWingStump  : gm.leftWingIntact,  baseModel, 1.0f, 0.0f, true);
    emitPart(ac.rightWingDetached ? gm.rightWingStump : gm.rightWingIntact, baseModel, 1.0f, 0.0f, true);
    emitPart(ac.tailDetached      ? gm.tailStump      : gm.tailIntact,      baseModel, 1.0f, 0.0f, true);

    auto hingeTransform = [&](const Vec3& pivot, const Vec3& axis, float angleRad) -> Mat4 {
        return baseModel * Mat4::Translation(pivot) * Mat4::RotationAxisAngle(axis, angleRad);
    };

    // Hinged Control Surfaces (rotating around actual local hinges in response to flight model deflections!)
    const float ailAngle  = ac.aileronDeflection * 0.40f;   // +/- 23 deg
    const float flapAngle = ac.flapExtension * 0.68f;       // Downward 0 -> 39 deg
    const float elevAngle = -ac.elevatorDeflection * 0.42f; // Stick back -> trailing edge UP!
    const float rudAngle  = -ac.rudderDeflection * 0.44f;   // Yaw right -> trailing edge right!

    if (!ac.leftWingDetached) {
        emitPart(gm.leftAileron, hingeTransform(gm.leftAileronPivot, gm.leftAileronAxis,  ailAngle));
        emitPart(gm.leftFlap,    hingeTransform(gm.leftFlapPivot,    gm.leftFlapAxis,     flapAngle));
    }
    if (!ac.rightWingDetached) {
        emitPart(gm.rightAileron, hingeTransform(gm.rightAileronPivot, gm.rightAileronAxis, -ailAngle));
        emitPart(gm.rightFlap,    hingeTransform(gm.rightFlapPivot,    gm.rightFlapAxis,     flapAngle));
    }
    if (!ac.tailDetached) {
        emitPart(gm.elevator, hingeTransform(gm.elevatorPivot, gm.elevatorAxis, elevAngle));
        emitPart(gm.rudder,   hingeTransform(gm.rudderPivot,   gm.rudderAxis,   rudAngle));
    }

    // Sequenced Retractable Landing Gear, Wheel-Well Doors, Suspension Compression & Spinning Tires!
    if (ac.gearExtension > 0.02f) {
        // Sequenced door & strut folding during 3.0s retraction:
        // gearExtension 1.0 (down) -> 0.0 (up)
        float strutFoldT = 1.0f - SmoothStep(0.14f, 0.90f, ac.gearExtension);
        float strutAngle = strutFoldT * 1.48f; // ~85 deg inward into wing well!
        // Door opens ahead of strut movement and closes flush at 0.0!
        float doorOpen = (ac.gearExtension < 0.16f) ? SmoothStep(0.0f, 0.16f, ac.gearExtension) : 1.0f;
        float doorAngle = (1.0f - doorOpen * (1.0f - strutFoldT * 0.92f)) * 1.52f;

        if (!ac.leftWingDetached) {
            Mat4 lStrutMat = hingeTransform(gm.leftGearStrutPivot, gm.leftGearStrutAxis, strutAngle);
            emitPart(gm.leftGearStrut, lStrutMat);
            emitPart(gm.leftGearDoor,  hingeTransform(gm.leftGearDoorPivot, gm.leftGearDoorAxis, doorAngle));
            // Wheel translates up along strut by live suspension compression AND spins by rotationAngleRad!
            Mat4 lWheelMat = lStrutMat *
                             Mat4::Translation(gm.leftWheelPivot - gm.leftGearStrutPivot + Vec3{0.0f, ac.wheels[0].compression, 0.0f}) *
                             Mat4::RotationAxisAngle(gm.leftWheelAxis, ac.wheels[0].rotationAngleRad);
            emitPart(gm.leftWheel, lWheelMat);
        }
        if (!ac.rightWingDetached) {
            Mat4 rStrutMat = hingeTransform(gm.rightGearStrutPivot, gm.rightGearStrutAxis, -strutAngle);
            emitPart(gm.rightGearStrut, rStrutMat);
            emitPart(gm.rightGearDoor,  hingeTransform(gm.rightGearDoorPivot, gm.rightGearDoorAxis, -doorAngle));
            Mat4 rWheelMat = rStrutMat *
                             Mat4::Translation(gm.rightWheelPivot - gm.rightGearStrutPivot + Vec3{0.0f, ac.wheels[1].compression, 0.0f}) *
                             Mat4::RotationAxisAngle(gm.rightWheelAxis, ac.wheels[1].rotationAngleRad);
            emitPart(gm.rightWheel, rWheelMat);
        }
        if (!ac.tailDetached) {
            float twFold = (1.0f - ac.gearExtension) * 1.15f;
            Mat4 twStrutMat = hingeTransform(gm.tailGearStrutPivot, gm.tailGearStrutAxis, twFold);
            emitPart(gm.tailGearStrut, twStrutMat);
            Mat4 twWheelMat = twStrutMat *
                              Mat4::Translation(gm.tailWheelPivot - gm.tailGearStrutPivot + Vec3{0.0f, ac.wheels[2].compression, 0.0f}) *
                              Mat4::RotationAxisAngle({0.0f, 1.0f, 0.0f}, -ac.controls.yawInput * 0.34f) *
                              Mat4::RotationAxisAngle(gm.tailWheelAxis, ac.wheels[2].rotationAngleRad);
            emitPart(gm.tailWheel, twWheelMat);
        }
    }

    // Propeller(s): Always preserve spinner; show individual twisted blades at low RPM (or stable shadow disk in shadow pass!)
    for (int p = 0; p < gm.numProps; ++p) {
        Mat4 hubMat = baseModel * Mat4::Translation(gm.propHubLocal[p]);
        Mat4 spinMat = hubMat * Mat4::RotationAxisAngle({0.0f, 0.0f, -1.0f}, ac.engines[p].propAngleRad);
        emitPart(gm.propSpinner, spinMat);

        float rpm = ac.engines[p].rpm;
        if (isShadowPass) {
            // Stable shadow at high RPM (prevents strobing blade shadow on runway!)
            if (rpm < 1100.0f) {
                emitPart(gm.propBladesLowRpm, spinMat);
            }
        } else if (rpm < 1350.0f) {
            emitPart(gm.propBladesLowRpm, spinMat);
        }
    }

    // Kestrel K-1: Eight Underwing Rocket Rails & Removable Rockets!
    if (ac.type == AircraftType::KestrelK1) {
        for (int r = 0; r < 8; ++r) {
            if (r < 4 && ac.leftWingDetached) continue;
            if (r >= 4 && ac.rightWingDetached) continue;
            Mat4 railMat = baseModel * Mat4::Translation(GetRocketRailLocalPosition(r));
            emitPart(gm.rocketRail, railMat);
            if ((ac.rocketRailMask & (1u << r)) != 0u) {
                emitPart(gm.rocketBody, railMat);
            }
        }
    }
}

void Renderer::RenderFrame(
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
    float gpuFrameMs) {
    m_lastDrawCalls = 0;
    m_lastVisibleTriangles = 0;

    VkExtent2D ext = vk.GetSwapchainExtent();
    if (ext.width == 0 || ext.height == 0) return;

    const float W = static_cast<float>(ext.width);
    const float H = static_cast<float>(ext.height);
    const float aspect = W / H;
    const uint32_t frameIdx = vk.GetCurrentFrameIndex();
    const float alpha = sim.GetInterpAlpha();

    const World& world = sim.GetWorld();
    const CameraSystem& cam = sim.GetCamera();
    const AircraftState& player = sim.GetPlayer();

    bool cameraCut = cam.IsLookingBackward() || sim.MutableCamera().ConsumeCameraCutFlag() || m_resetTemporalHistory;
    m_resetTemporalHistory = false;

    // -------------------------------------------------------------------------
    // 1. Populate SceneUBO & DecalUBO (with Smooth Eye Adaptation!)
    // -------------------------------------------------------------------------
    const Vec3 sunDir = World::GetSunDirection();
    const float lookIntoSun = Saturate(cam.GetForward().Dot(sunDir));
    const float playerCloudDens = world.SampleCloudDensity(cam.GetPosition(), sim.GetSimTimeSec());
    // Smooth eye adaptation: slightly lower exposure when staring into bright sun or high above bright cloud tops
    float targetExposure = Lerp(0.96f, 0.78f, lookIntoSun * 0.65f + SmoothStep(600.0f, 2200.0f, cam.GetPosition().y) * 0.35f);
    m_adaptedExposure = Lerp(m_adaptedExposure, targetExposure, Saturate(frameDt * 2.2f));

    Mat4 view = cam.GetViewMatrix();
    Mat4 proj = cam.GetProjMatrix(aspect, 0.25f, 65000.0f);
    Mat4 viewProj = proj * view;

    SceneUboData ubo{};
    ubo.view = view;
    ubo.proj = proj;
    ubo.viewProj = viewProj;
    ubo.invViewProj = viewProj.Inverted();
    ubo.prevViewProj = cameraCut ? viewProj : m_prevViewProj;
    ComputeStabilizedShadowCascades(cam, aspect, ubo.shadowViewProj);
    ubo.shadowSplits = {45.0f, 340.0f, 2600.0f, 0.88f};
    ubo.cameraPosTime = {cam.GetPosition().x, cam.GetPosition().y, cam.GetPosition().z, sim.GetSimTimeSec()};
    // Warm late-afternoon sun (22 deg elevation, azimuth 285 deg) & cool blue shadows / pale atmospheric haze
    ubo.sunDirIntensity = {sunDir.x, sunDir.y, sunDir.z, 3.65f};
    ubo.sunColorExposure = {1.0f, 0.83f, 0.63f, m_adaptedExposure};
    ubo.skyHorizonColor = {0.56f, 0.67f, 0.78f, 0.42f};
    ubo.skyZenithColor  = {0.10f, 0.24f, 0.54f, World::kWindSpeedFromNorth};
    ubo.viewportParams  = {W, H, 1.0f / W, 1.0f / H};
    ubo.qualityParams   = {
        static_cast<float>(m_quality.cloudRaymarchSteps),
        static_cast<float>(kCubemapMips),
        cameraCut ? 1.0f : 0.0f,
        playerCloudDens
    };

    // Wheel-ground contact shadow positions for player aircraft
    const AircraftTuning& pTuning = GetAircraftTuning(player.type);
    Vec3 pPos = player.InterpolatedPosition(alpha);
    Quat pRot = player.InterpolatedOrientation(alpha);
    for (int w = 0; w < 3; ++w) {
        if (player.wheels[w].onGround && player.gearExtension > 0.8f) {
            Vec3 tireBot = pPos + pRot.Rotate(pTuning.wheelAttachLocal[w] - Vec3{0.0f, pTuning.wheelRadius[w] - player.wheels[w].compression, 0.0f});
            ubo.wheelContactWorld[w] = {tireBot.x, tireBot.y, tireBot.z, pTuning.wheelRadius[w] * 1.45f};
        } else {
            ubo.wheelContactWorld[w] = {0.0f, 0.0f, 0.0f, 0.0f};
        }
    }

    // Dynamic explosion / gunfire flash point lights
    const auto& flashes = sim.GetCombat().GetFlashLights();
    int flSlot = 0;
    for (const auto& fl : flashes) {
        if (!fl.active || flSlot >= 8) continue;
        float fade = 1.0f - Saturate(fl.ageSec / std::max(fl.lifetimeSec, 0.01f));
        ubo.flashLightPosRadius[flSlot] = {fl.position.x, fl.position.y, fl.position.z, fl.radius};
        ubo.flashLightColorIntensity[flSlot] = {fl.color.x, fl.color.y, fl.color.z, fl.intensity * fade * fade};
        flSlot++;
    }
    std::memcpy(m_frameBuffers[frameIdx].mainSceneUbo.mapped, &ubo, sizeof(ubo));

    // Pack persistent local bullet holes & scorch decals across active aircraft
    DecalUboData decalData{};
    int totalDecals = 0;
    std::vector<std::pair<int, int>> acDecalRanges(sim.GetAircraft().size(), {0, 0});
    for (size_t ai = 0; ai < sim.GetAircraft().size(); ++ai) {
        const auto& ac = sim.GetAircraft()[ai];
        int start = totalDecals;
        int cnt = 0;
        for (const auto& d : ac.decals) {
            if (totalDecals >= 128) break;
            float packedW = std::floor(Clamp(d.scorch, 0.1f, 0.9f) * 10.0f) + Clamp(d.radius, 0.05f, 0.95f);
            decalData.decals[totalDecals++] = {d.localPos.x, d.localPos.y, d.localPos.z, packedW};
            cnt++;
        }
        acDecalRanges[ai] = {start, cnt};
    }
    std::memcpy(m_frameBuffers[frameIdx].decalUbo.mapped, &decalData, sizeof(decalData));

    // -------------------------------------------------------------------------
    // 2. Dynamic Environment Cubemap Update (All 6 faces before Frame 0 / Restart, 1 face/frame during flight!)
    // -------------------------------------------------------------------------
    if (m_forceFullCubemapRefresh) {
        for (int face = 0; face < 6; ++face) {
            RecordCubemapFaceUpdate(vk, cmd, frameIdx, face, sim);
        }
        m_forceFullCubemapRefresh = false;
        m_nextCubemapFace = 0;
    } else if (m_quality.dynamicCubemapUpdates && !sim.IsPaused()) {
        RecordCubemapFaceUpdate(vk, cmd, frameIdx, static_cast<int>(m_nextCubemapFace), sim);
        m_nextCubemapFace = (m_nextCubemapFace + 1) % 6;
    }

    // -------------------------------------------------------------------------
    // 3. Stabilized 3-Cascade Shadow Map Pass
    // -------------------------------------------------------------------------
    uint32_t smRes = m_quality.shadowMapResolution;
    for (int c = 0; c < 3; ++c) {
        VkClearValue shClear{};
        shClear.depthStencil = {1.0f, 0};

        VkRenderPassBeginInfo rpBegin{};
        rpBegin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        rpBegin.renderPass = m_shadowRenderPass;
        rpBegin.framebuffer = m_shadowFramebuffers[c];
        rpBegin.renderArea = {{0, 0}, {smRes, smRes}};
        rpBegin.clearValueCount = 1;
        rpBegin.pClearValues = &shClear;
        vkCmdBeginRenderPass(cmd, &rpBegin, VK_SUBPASS_CONTENTS_INLINE);

        VkViewport vp{0.0f, 0.0f, static_cast<float>(smRes), static_cast<float>(smRes), 0.0f, 1.0f};
        VkRect2D sc{{0, 0}, {smRes, smRes}};
        vkCmdSetViewport(cmd, 0, 1, &vp);
        vkCmdSetScissor(cmd, 0, 1, &sc);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_shadowPipeline);

        const Mat4& lvp = ubo.shadowViewProj[c];
        const float maxDist = (c == 0) ? 140.0f : ((c == 1) ? 750.0f : 4200.0f);

        // Aircraft cast crisp moving shadows on runway & terrain!
        for (const auto& ac : sim.GetAircraft()) {
            if (!ac.active) continue;
            if ((ac.position - cam.GetPosition()).Length() > maxDist) continue;
            DrawArticulatedAircraft(cmd, m_shadowPipelineLayout, true, lvp, ac, alpha, cam.GetPosition(), 0, 0, false);
        }

        // Scenery & trees in range
        for (const auto& obj : world.GetScenery()) {
            if ((obj.position - cam.GetPosition()).LengthSq() > maxDist * maxDist) continue;
            ShadowPushData sp{Mat4::Translation(obj.position) * obj.orientation.ToMat4(), lvp};
            vkCmdPushConstants(cmd, m_shadowPipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(sp), &sp);
            DrawMesh(cmd, m_gpuScenery[static_cast<size_t>(obj.kind)]);
        }

        if (c >= 1) {
            // Terrain self-shadowing in medium & far cascades
            ShadowPushData sp{Mat4::Identity(), lvp};
            vkCmdPushConstants(cmd, m_shadowPipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(sp), &sp);
            DrawMesh(cmd, m_gpuTerrain);
        }
        if (c <= 1) {
            for (const auto& tr : world.GetTrees()) {
                if ((tr.position - cam.GetPosition()).LengthSq() > 420.0f * 420.0f) continue;
                Mat4 tm = Mat4::Translation(tr.position) *
                          Mat4::RotationAxisAngle({0.0f, 1.0f, 0.0f}, tr.rotationY) *
                          Mat4::Scale({tr.scale, tr.scale, tr.scale});
                ShadowPushData sp{tm, lvp};
                vkCmdPushConstants(cmd, m_shadowPipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(sp), &sp);
                DrawMesh(cmd, m_gpuTree);
            }
        }

        vkCmdEndRenderPass(cmd);
    }

    // -------------------------------------------------------------------------
    // 4. Main HDR Opaque Scene Pass (Sky, Terrain, Runway, Scenery, Trees, Aircraft, Debris)
    // -------------------------------------------------------------------------
    Frustum frustum = Frustum::FromViewProjReversedZ(viewProj);
    VkDescriptorSet mainSceneSet = m_mainSceneSets[frameIdx];

    {
        VkClearValue clears[2] = {};
        clears[0].color = {{0.12f, 0.24f, 0.45f, 1.0f}};
        clears[1].depthStencil = {0.0f, 0}; // Reversed-Z far plane = 0.0!

        VkRenderPassBeginInfo rpBegin{};
        rpBegin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        rpBegin.renderPass = m_hdrOpaqueRenderPass;
        rpBegin.framebuffer = m_hdrOpaqueFramebuffer;
        rpBegin.renderArea = {{0, 0}, ext};
        rpBegin.clearValueCount = 2;
        rpBegin.pClearValues = clears;
        vkCmdBeginRenderPass(cmd, &rpBegin, VK_SUBPASS_CONTENTS_INLINE);

        VkViewport vp{0.0f, 0.0f, W, H, 0.0f, 1.0f};
        VkRect2D sc{{0, 0}, ext};
        vkCmdSetViewport(cmd, 0, 1, &vp);
        vkCmdSetScissor(cmd, 0, 1, &sc);

        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pbrPipelineLayout, 0, 1, &mainSceneSet, 0, nullptr);

        // 4A. Procedural Sky Dome
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_skyPipeline);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        m_lastDrawCalls++;

        // 4B. Terrain & Runway
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pbrOpaquePipeline);
        ObjectPushData pc{};
        pc.model = Mat4::Identity();
        pc.tintAndMode = {1.0f, 1.0f, 1.0f, 1.0f};
        pc.customParams = {0.15f, 0.0f, 0.0f, 0.0f};
        vkCmdPushConstants(cmd, m_pbrPipelineLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
        DrawMesh(cmd, m_gpuTerrain);
        DrawMesh(cmd, m_gpuRunway);

        // 4C. Frustum-Culled Scenery Landmarks
        pc.customParams = {0.35f, 0.0f, 0.0f, 0.0f};
        for (const auto& obj : world.GetScenery()) {
            const GpuMesh& mesh = m_gpuScenery[static_cast<size_t>(obj.kind)];
            if (!frustum.IntersectsSphere(obj.position, mesh.boundingRadius + 6.0f)) continue;
            pc.model = Mat4::Translation(obj.position) * obj.orientation.ToMat4();
            vkCmdPushConstants(cmd, m_pbrPipelineLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
            DrawMesh(cmd, mesh);

            if (obj.kind == SceneryKind::WindsockMast) {
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pbrDoubleSidedPipeline);
                DrawMesh(cmd, m_gpuWindsockCone);
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pbrOpaquePipeline);
            }
        }

        // 4D. Frustum & Distance-Culled Forest Trees
        pc.customParams = {0.08f, 0.0f, 0.0f, 0.0f};
        for (const auto& tr : world.GetTrees()) {
            float d2 = (tr.position - cam.GetPosition()).LengthSq();
            if (d2 > 6500.0f * 6500.0f) continue;
            if (!frustum.IntersectsSphere(tr.position + Vec3{0.0f, 5.0f * tr.scale, 0.0f}, 8.0f * tr.scale)) continue;
            pc.model = Mat4::Translation(tr.position) *
                       Mat4::RotationAxisAngle({0.0f, 1.0f, 0.0f}, tr.rotationY) *
                       Mat4::Scale({tr.scale, tr.scale, tr.scale});
            float tint = Lerp(0.85f, 1.15f, tr.colorTint);
            pc.tintAndMode = {tint, Lerp(0.92f, 1.08f, tr.colorTint), tint * 0.9f, 1.0f};
            vkCmdPushConstants(cmd, m_pbrPipelineLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
            DrawMesh(cmd, m_gpuTree);
        }

        // 4E. Articulated Aircraft (Opaque Airframes, Surfaces, Gear, Rockets & Exposed Spars)
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pbrDoubleSidedPipeline);
        for (size_t ai = 0; ai < sim.GetAircraft().size(); ++ai) {
            const auto& ac = sim.GetAircraft()[ai];
            if (!ac.active) continue;
            Vec3 acPos = ac.InterpolatedPosition(alpha);
            if (!ac.isPlayer && !frustum.IntersectsSphere(acPos, GetAircraftBroadphaseRadius(ac.type) + 4.0f)) continue;
            DrawArticulatedAircraft(cmd, m_pbrPipelineLayout, false, Mat4::Identity(), ac, alpha, cam.GetPosition(),
                                    acDecalRanges[ai].first, acDecalRanges[ai].second, false);
        }

        // 4F. Detached Tumbling Wreck & Debris Pieces + Active Rockets & Emissive Tracers
        pc.tintAndMode = {1.0f, 1.0f, 1.0f, 1.0f};
        pc.customParams = {0.75f, 0.0f, 0.0f, 0.0f};
        for (const auto& d : sim.GetCombat().GetDebris()) {
            if (!d.active) continue;
            Vec3 dp = Lerp(d.prevPosition, d.position, alpha);
            if (!frustum.IntersectsSphere(dp, 12.0f)) continue;
            Quat dq = Quat::Slerp(d.prevOrientation, d.orientation, alpha);
            pc.model = Mat4::Translation(dp) * dq.ToMat4() * Mat4::Scale(d.scale);

            const GpuMesh* mesh = &m_gpuDebrisMetalShard;
            size_t acIdx = static_cast<size_t>(d.sourceAircraft);
            switch (d.kind) {
                case DebrisKind::DetachedLeftWing:
                    pc.model = pc.model * Mat4::Scale({-1.0f, 1.0f, 1.0f});
                    mesh = &m_gpuDetachedWing[acIdx];
                    break;
                case DebrisKind::DetachedRightWing:
                    mesh = &m_gpuDetachedWing[acIdx];
                    break;
                case DebrisKind::DetachedTail:
                    mesh = &m_gpuDetachedTail[acIdx];
                    break;
                case DebrisKind::CowlingPanel:   mesh = &m_gpuDebrisCowling; break;
                case DebrisKind::PropellerBlade: mesh = &m_gpuDebrisPropBlade; break;
                case DebrisKind::EngineBlock:    mesh = &m_gpuDebrisEngineBlock; break;
                case DebrisKind::MetalShard:     mesh = &m_gpuDebrisMetalShard; break;
            }
            vkCmdPushConstants(cmd, m_pbrPipelineLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
            DrawMesh(cmd, *mesh);
        }

        // Active simulated rockets & visible tracer rounds
        for (const auto& pr : sim.GetCombat().GetProjectiles()) {
            if (!pr.active) continue;
            if (pr.kind == ProjectileKind::Bullet && !pr.isTracer) continue;
            Vec3 pp = Lerp(pr.prevPosition, pr.position, alpha);
            if (!frustum.IntersectsSphere(pp, 6.0f)) continue;
            Quat pq = Quat::LookRotation(pr.velocity.Normalized({0.0f, 0.0f, -1.0f}), {0.0f, 1.0f, 0.0f});
            pc.model = Mat4::Translation(pp) * pq.ToMat4();
            pc.tintAndMode = {1.0f, 1.0f, 1.0f, 1.0f};
            vkCmdPushConstants(cmd, m_pbrPipelineLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
            DrawMesh(cmd, pr.kind == ProjectileKind::Rocket ? m_gpuActiveRocket : m_gpuTracerBolt);
        }

        vkCmdEndRenderPass(cmd);
    }

    // -------------------------------------------------------------------------
    // 5. Copy Opaque Reversed-Z Depth Buffer -> m_opaqueDepthCopy (for Ocean Foam, 3D Clouds, Soft Particles & Sun Flare Occlusion!)
    // -------------------------------------------------------------------------
    vk.CmdTransitionImage(cmd, m_opaqueDepthCopy.image, VK_IMAGE_ASPECT_DEPTH_BIT,
                          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                          VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                          VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);

    VkImageCopy depthCopyRegion{};
    depthCopyRegion.srcSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
    depthCopyRegion.dstSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
    depthCopyRegion.extent = {ext.width, ext.height, 1};
    vkCmdCopyImage(cmd, m_hdrDepth.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   m_opaqueDepthCopy.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &depthCopyRegion);

    vk.CmdTransitionImage(cmd, m_opaqueDepthCopy.image, VK_IMAGE_ASPECT_DEPTH_BIT,
                          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                          VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                          VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);

    vk.CmdTransitionImage(cmd, m_hdrDepth.image, VK_IMAGE_ASPECT_DEPTH_BIT,
                          VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                          VK_ACCESS_TRANSFER_READ_BIT,
                          VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                          VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);

    // -------------------------------------------------------------------------
    // 6. Half-Resolution 3D Volumetric Cumulus Cloud Raymarching Pass
    // -------------------------------------------------------------------------
    uint32_t cloudTargetIdx = m_cloudPingPong;
    m_cloudPingPong = 1u - m_cloudPingPong;
    {
        uint32_t halfW = m_cloudHalf[cloudTargetIdx].width;
        uint32_t halfH = m_cloudHalf[cloudTargetIdx].height;
        VkRenderPassBeginInfo rpBegin{};
        rpBegin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        rpBegin.renderPass = m_cloudHalfRenderPass;
        rpBegin.framebuffer = m_cloudHalfFramebuffers[cloudTargetIdx];
        rpBegin.renderArea = {{0, 0}, {halfW, halfH}};
        vkCmdBeginRenderPass(cmd, &rpBegin, VK_SUBPASS_CONTENTS_INLINE);

        VkViewport vp{0.0f, 0.0f, static_cast<float>(halfW), static_cast<float>(halfH), 0.0f, 1.0f};
        VkRect2D sc{{0, 0}, {halfW, halfH}};
        vkCmdSetViewport(cmd, 0, 1, &vp);
        vkCmdSetScissor(cmd, 0, 1, &sc);

        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_cloudMarchPipeline);
        VkDescriptorSet sets[2] = {mainSceneSet, m_cloudMarchSets[cloudTargetIdx]};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_cloudPipelineLayout, 0, 2, sets, 0, nullptr);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        m_lastDrawCalls++;

        vkCmdEndRenderPass(cmd);
    }

    // -------------------------------------------------------------------------
    // 7. HDR Composite Pass: Ocean + Bilateral Volumetric Cloud Upsample + Canopy Glass, Prop Blur Disk & Soft World-Space Particles
    // -------------------------------------------------------------------------
    m_scratchAlphaParticles.clear();
    m_scratchAdditiveParticles.clear();

    const Vec3 camRight = cam.GetRight();
    const Vec3 camUp = cam.GetUp();
    for (const auto& pt : sim.GetCombat().GetParticles()) {
        if (!pt.active) continue;
        Vec3 pWorld = Lerp(pt.prevPosition, pt.position, alpha);
        if (!frustum.IntersectsSphere(pWorld, pt.sizeEnd + 2.0f)) continue;

        float tAge = Saturate(pt.ageSec / std::max(pt.lifetimeSec, 0.01f));
        float size = Lerp(pt.sizeStart, pt.sizeEnd, SmoothStep(0.0f, 1.0f, tAge));
        float fadeIn = SmoothStep(0.0f, 0.08f, tAge);
        float fadeOut = 1.0f - SmoothStep(0.45f, 1.0f, tAge);
        Vec4 col = pt.color;
        col.w *= fadeIn * fadeOut;

        // Attenuate distant smoke & particles behind clouds!
        float cloudTrans = 1.0f;
        if ((pWorld - cam.GetPosition()).LengthSq() > 140.0f * 140.0f) {
            cloudTrans = world.ComputeCloudTransmittance(cam.GetPosition(), pWorld, sim.GetSimTimeSec(), 6);
        }

        Vec3 axisU{}, axisV{};
        if (pt.kind == ParticleKind::WaterFoamRing) {
            axisU = {size, 0.0f, 0.0f};
            axisV = {0.0f, 0.0f, size};
        } else if (pt.kind == ParticleKind::GroundScorch) {
            Vec3 n = pt.velocity.Normalized({0.0f, 1.0f, 0.0f});
            Vec3 ref = (std::fabs(n.y) < 0.9f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
            axisU = ref.Cross(n).Normalized() * size;
            axisV = n.Cross(axisU).Normalized() * size;
        } else {
            float cr = std::cos(pt.rotationRad);
            float sr = std::sin(pt.rotationRad);
            axisU = (camRight * cr - camUp * sr) * size;
            axisV = (camRight * sr + camUp * cr) * size;
        }

        bool additive = (pt.kind == ParticleKind::FireFlash || pt.kind == ParticleKind::Spark);
        auto& dstVec = additive ? m_scratchAdditiveParticles : m_scratchAlphaParticles;
        if (m_scratchAlphaParticles.size() + m_scratchAdditiveParticles.size() + 6 > kMaxParticleVertices) break;

        Vec4 params{static_cast<float>(pt.kind), cloudTrans, std::max(0.35f, size * 0.75f), tAge};
        Vec3 p0 = pWorld - axisU - axisV;
        Vec3 p1 = pWorld + axisU - axisV;
        Vec3 p2 = pWorld + axisU + axisV;
        Vec3 p3 = pWorld - axisU + axisV;

        dstVec.push_back({p0, {0.0f, 0.0f}, col, params});
        dstVec.push_back({p1, {1.0f, 0.0f}, col, params});
        dstVec.push_back({p2, {1.0f, 1.0f}, col, params});
        dstVec.push_back({p0, {0.0f, 0.0f}, col, params});
        dstVec.push_back({p2, {1.0f, 1.0f}, col, params});
        dstVec.push_back({p3, {0.0f, 1.0f}, col, params});
    }

    size_t alphaPartCount = m_scratchAlphaParticles.size();
    size_t addPartCount   = m_scratchAdditiveParticles.size();
    if (alphaPartCount > 0) {
        std::memcpy(m_frameBuffers[frameIdx].particleVb.mapped, m_scratchAlphaParticles.data(), alphaPartCount * sizeof(ParticleVertex));
    }
    if (addPartCount > 0) {
        std::memcpy(static_cast<uint8_t*>(m_frameBuffers[frameIdx].particleVb.mapped) + alphaPartCount * sizeof(ParticleVertex),
                    m_scratchAdditiveParticles.data(), addPartCount * sizeof(ParticleVertex));
    }

    {
        VkRenderPassBeginInfo rpBegin{};
        rpBegin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        rpBegin.renderPass = m_hdrLoadRenderPass;
        rpBegin.framebuffer = m_hdrLoadFramebuffer;
        rpBegin.renderArea = {{0, 0}, ext};
        vkCmdBeginRenderPass(cmd, &rpBegin, VK_SUBPASS_CONTENTS_INLINE);

        VkViewport vp{0.0f, 0.0f, W, H, 0.0f, 1.0f};
        VkRect2D sc{{0, 0}, ext};
        vkCmdSetViewport(cmd, 0, 1, &vp);
        vkCmdSetScissor(cmd, 0, 1, &sc);

        // 7A. Ocean Water (writes Reversed-Z depth so clouds & particles composite cleanly above sea!)
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_oceanPipeline);
        VkDescriptorSet oceanSets[2] = {mainSceneSet, m_oceanDepthSet};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_oceanPipelineLayout, 0, 2, oceanSets, 0, nullptr);
        DrawMesh(cmd, m_gpuOcean);

        // 7B. Bilateral Depth-Aware Volumetric Cloud Composite (respects opaque terrain & aircraft wing edges!)
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_cloudCompositePipeline);
        VkDescriptorSet cloudCompSets[2] = {mainSceneSet, m_cloudCompositeSets[cloudTargetIdx]};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_cloudPipelineLayout, 0, 2, cloudCompSets, 0, nullptr);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        m_lastDrawCalls++;

        // 7C. World-Space Soft Particles (Smoke, Rocket Trails, Water Plumes, Foam Rings, Fireballs, Sparks)
        if (alphaPartCount + addPartCount > 0) {
            VkDeviceSize pOffset = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &m_frameBuffers[frameIdx].particleVb.buffer, &pOffset);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_particlePipelineLayout, 0, 2, oceanSets, 0, nullptr);

            if (alphaPartCount > 0) {
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_particleAlphaPipeline);
                vkCmdDraw(cmd, static_cast<uint32_t>(alphaPartCount), 1, 0, 0);
                m_lastDrawCalls++;
                m_lastVisibleTriangles += static_cast<uint32_t>(alphaPartCount / 3);
            }
            if (addPartCount > 0) {
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_particleAdditivePipeline);
                vkCmdDraw(cmd, static_cast<uint32_t>(addPartCount), 1, static_cast<uint32_t>(alphaPartCount), 0);
                m_lastDrawCalls++;
                m_lastVisibleTriangles += static_cast<uint32_t>(addPartCount / 3);
            }
        }

        // 7D. Transparent Aircraft Canopy Glazing & High-RPM Swept Propeller Blur Disk
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pbrAlphaPipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pbrPipelineLayout, 0, 1, &mainSceneSet, 0, nullptr);
        for (size_t ai = 0; ai < sim.GetAircraft().size(); ++ai) {
            const auto& ac = sim.GetAircraft()[ai];
            if (!ac.active) continue;
            DrawArticulatedAircraft(cmd, m_pbrPipelineLayout, false, Mat4::Identity(), ac, alpha, cam.GetPosition(), 0, 0, true);
        }

        vkCmdEndRenderPass(cmd);
    }

    // -------------------------------------------------------------------------
    // 8. Restrained HDR Bloom Pass (Bright Extract -> Tent Blur)
    // -------------------------------------------------------------------------
    {
        uint32_t bw = m_bloomA.width;
        uint32_t bh = m_bloomA.height;
        VkViewport vp{0.0f, 0.0f, static_cast<float>(bw), static_cast<float>(bh), 0.0f, 1.0f};
        VkRect2D sc{{0, 0}, {bw, bh}};

        // Pass A: Downsample bright HDR extraction
        VkRenderPassBeginInfo rpA{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, nullptr, m_bloomRenderPass, m_bloomFramebufferA, {{0, 0}, {bw, bh}}, 0, nullptr};
        vkCmdBeginRenderPass(cmd, &rpA, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdSetViewport(cmd, 0, 1, &vp);
        vkCmdSetScissor(cmd, 0, 1, &sc);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_bloomPipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_bloomPipelineLayout, 0, 1, &m_bloomExtractSet, 0, nullptr);
        Vec4 bp0{1.0f / W, 1.0f / H, 1.35f, 0.0f};
        vkCmdPushConstants(cmd, m_bloomPipelineLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(bp0), &bp0);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        m_lastDrawCalls++;
        vkCmdEndRenderPass(cmd);

        // Pass B: Tent filter blur
        VkRenderPassBeginInfo rpB{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, nullptr, m_bloomRenderPass, m_bloomFramebufferB, {{0, 0}, {bw, bh}}, 0, nullptr};
        vkCmdBeginRenderPass(cmd, &rpB, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdSetViewport(cmd, 0, 1, &vp);
        vkCmdSetScissor(cmd, 0, 1, &sc);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_bloomPipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_bloomPipelineLayout, 0, 1, &m_bloomBlurSet, 0, nullptr);
        Vec4 bp1{1.0f / static_cast<float>(bw), 1.0f / static_cast<float>(bh), 0.0f, 1.0f};
        vkCmdPushConstants(cmd, m_bloomPipelineLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(bp1), &bp1);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        m_lastDrawCalls++;
        vkCmdEndRenderPass(cmd);
    }

    // -------------------------------------------------------------------------
    // 9. Swapchain Pass: ACES Tonemapping + Sun Flare Occlusion + FXAA + 2D HUD & Custom Font!
    // -------------------------------------------------------------------------
    RenderDiagnostics diag{};
    diag.fps = fps;
    diag.cpuFrameMs = cpuFrameMs;
    diag.gpuFrameMs = gpuFrameMs;
    diag.gpuTimeAvailable = vk.SupportsGpuTimestamps();
    diag.visibleTriangles = m_lastVisibleTriangles;
    diag.drawCalls = m_lastDrawCalls + 2u; // Include tonemap & HUD draws
    diag.qualityPreset = m_quality.preset;

    m_hudRenderer.BuildHudVertices(
        sim, m_fontAtlas, ext.width, ext.height,
        cleanCaptureModeF2, showControlsHelpH, showDiagnosticsF3,
        isBenchmarkMode, benchmarkTimeSec, diag, m_scratchUiVerts);

    size_t uiVertCount = std::min(m_scratchUiVerts.size(), kMaxUiVertices);
    if (uiVertCount > 0) {
        std::memcpy(m_frameBuffers[frameIdx].uiVb.mapped, m_scratchUiVerts.data(), uiVertCount * sizeof(UiVertex));
    }

    // Evaluate sun screen projection & cloud transmittance for lens flare fading
    Vec4 sunClip = viewProj * Vec4(cam.GetPosition() + sunDir * 30000.0f, 1.0f);
    bool sunInFront = (sunClip.w > 0.0f);
    Vec2 sunUv{0.5f, 0.5f};
    float sunEdgeFade = 0.0f;
    if (sunInFront) {
        sunUv.x = (sunClip.x / sunClip.w) * 0.5f + 0.5f;
        sunUv.y = (sunClip.y / sunClip.w) * 0.5f + 0.5f;
        float edgeDist = std::max(std::fabs(sunUv.x - 0.5f), std::fabs(sunUv.y - 0.5f));
        sunEdgeFade = SmoothStep(0.65f, 0.42f, edgeDist);
    }
    float sunCloudTrans = (sunEdgeFade > 0.01f)
        ? world.ComputeCloudTransmittance(cam.GetPosition(), cam.GetPosition() + sunDir * 8000.0f, sim.GetSimTimeSec(), 10)
        : 0.0f;

    {
        VkRenderPassBeginInfo rpBegin{};
        rpBegin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        rpBegin.renderPass = m_swapchainRenderPass;
        rpBegin.framebuffer = m_swapchainFramebuffers[swapchainImageIndex];
        rpBegin.renderArea = {{0, 0}, ext};
        vkCmdBeginRenderPass(cmd, &rpBegin, VK_SUBPASS_CONTENTS_INLINE);

        VkViewport vp{0.0f, 0.0f, W, H, 0.0f, 1.0f};
        VkRect2D sc{{0, 0}, ext};
        vkCmdSetViewport(cmd, 0, 1, &vp);
        vkCmdSetScissor(cmd, 0, 1, &sc);

        // 9A. Post-Processing (Tonemap, Restrained Bloom, Occluded Sun Flare & FXAA)
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_tonemapPipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_tonemapPipelineLayout, 0, 1, &m_tonemapSet, 0, nullptr);
        Vec4 tonePush[2] = {
            {m_adaptedExposure, 0.14f, vk.IsSwapchainSrgb() ? 0.0f : 1.0f, aspect},
            {sunUv.x, sunUv.y, sunEdgeFade * sunCloudTrans, sunInFront ? 1.0f : 0.0f}
        };
        vkCmdPushConstants(cmd, m_tonemapPipelineLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(tonePush), tonePush);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        m_lastDrawCalls++;

        // 9B. 2D HUD, Menus & Custom English Font Overlay (rendered crisp after post-processing!)
        if (uiVertCount > 0) {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_uiPipeline);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_uiPipelineLayout, 0, 1, &m_uiFontSet, 0, nullptr);
            Vec4 uiPush{W, H, 2.0f / W, 2.0f / H};
            vkCmdPushConstants(cmd, m_uiPipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(uiPush), &uiPush);
            VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &m_frameBuffers[frameIdx].uiVb.buffer, &offset);
            vkCmdDraw(cmd, static_cast<uint32_t>(uiVertCount), 1, 0, 0);
            m_lastDrawCalls++;
        }

        vkCmdEndRenderPass(cmd);
    }

    m_prevViewProj = viewProj;
}

void Renderer::Shutdown(VulkanContext& vk) {
    VkDevice dev = vk.GetDevice();
    if (dev == VK_NULL_HANDLE) return;
    vkDeviceWaitIdle(dev);

    DestroyPipelines(vk);
    DestroyRenderTargetsAndFramebuffers(vk);
    DestroyShadowResources(vk);
    DestroyCubemapResources(vk);

    if (m_hdrOpaqueRenderPass) { vkDestroyRenderPass(dev, m_hdrOpaqueRenderPass, nullptr); m_hdrOpaqueRenderPass = VK_NULL_HANDLE; }
    if (m_hdrLoadRenderPass)   { vkDestroyRenderPass(dev, m_hdrLoadRenderPass, nullptr);   m_hdrLoadRenderPass = VK_NULL_HANDLE; }
    if (m_cloudHalfRenderPass) { vkDestroyRenderPass(dev, m_cloudHalfRenderPass, nullptr); m_cloudHalfRenderPass = VK_NULL_HANDLE; }
    if (m_bloomRenderPass)     { vkDestroyRenderPass(dev, m_bloomRenderPass, nullptr);     m_bloomRenderPass = VK_NULL_HANDLE; }
    if (m_swapchainRenderPass) { vkDestroyRenderPass(dev, m_swapchainRenderPass, nullptr); m_swapchainRenderPass = VK_NULL_HANDLE; }

    if (m_descriptorPool)      { vkDestroyDescriptorPool(dev, m_descriptorPool, nullptr); m_descriptorPool = VK_NULL_HANDLE; }
    if (m_sceneSetLayout)      { vkDestroyDescriptorSetLayout(dev, m_sceneSetLayout, nullptr); m_sceneSetLayout = VK_NULL_HANDLE; }
    if (m_depthCloudSetLayout) { vkDestroyDescriptorSetLayout(dev, m_depthCloudSetLayout, nullptr); m_depthCloudSetLayout = VK_NULL_HANDLE; }
    if (m_singleTexSetLayout)  { vkDestroyDescriptorSetLayout(dev, m_singleTexSetLayout, nullptr); m_singleTexSetLayout = VK_NULL_HANDLE; }
    if (m_tonemapSetLayout)    { vkDestroyDescriptorSetLayout(dev, m_tonemapSetLayout, nullptr); m_tonemapSetLayout = VK_NULL_HANDLE; }

    for (auto& fb : m_frameBuffers) {
        vk.DestroyBuffer(fb.mainSceneUbo);
        for (auto& c : fb.cubeSceneUbos) vk.DestroyBuffer(c);
        vk.DestroyBuffer(fb.decalUbo);
        vk.DestroyBuffer(fb.particleVb);
        vk.DestroyBuffer(fb.uiVb);
    }

    if (m_linearAnisoSampler)   { vkDestroySampler(dev, m_linearAnisoSampler, nullptr);   m_linearAnisoSampler = VK_NULL_HANDLE; }
    if (m_linearClampSampler)   { vkDestroySampler(dev, m_linearClampSampler, nullptr);   m_linearClampSampler = VK_NULL_HANDLE; }
    if (m_shadowCompareSampler) { vkDestroySampler(dev, m_shadowCompareSampler, nullptr); m_shadowCompareSampler = VK_NULL_HANDLE; }
    if (m_cubemapSampler)       { vkDestroySampler(dev, m_cubemapSampler, nullptr);       m_cubemapSampler = VK_NULL_HANDLE; }

    vk.DestroyImage(m_albedoTex);
    vk.DestroyImage(m_normalTex);
    vk.DestroyImage(m_pbrTex);
    vk.DestroyImage(m_fontTex);

    for (size_t i = 0; i < 3; ++i) {
        auto& g = m_gpuAircraft[i];
        DestroyMesh(vk, g.fuselageCore);
        DestroyMesh(vk, g.leftWingIntact);
        DestroyMesh(vk, g.leftWingStump);
        DestroyMesh(vk, g.rightWingIntact);
        DestroyMesh(vk, g.rightWingStump);
        DestroyMesh(vk, g.tailIntact);
        DestroyMesh(vk, g.tailStump);
        DestroyMesh(vk, g.leftAileron);
        DestroyMesh(vk, g.rightAileron);
        DestroyMesh(vk, g.leftFlap);
        DestroyMesh(vk, g.rightFlap);
        DestroyMesh(vk, g.elevator);
        DestroyMesh(vk, g.rudder);
        DestroyMesh(vk, g.leftGearStrut);
        DestroyMesh(vk, g.rightGearStrut);
        DestroyMesh(vk, g.tailGearStrut);
        DestroyMesh(vk, g.leftGearDoor);
        DestroyMesh(vk, g.rightGearDoor);
        DestroyMesh(vk, g.leftWheel);
        DestroyMesh(vk, g.rightWheel);
        DestroyMesh(vk, g.tailWheel);
        DestroyMesh(vk, g.propSpinner);
        DestroyMesh(vk, g.propBladesLowRpm);
        DestroyMesh(vk, g.propBlurDiskHighRpm);
        DestroyMesh(vk, g.canopyGlass);
        DestroyMesh(vk, g.rocketRail);
        DestroyMesh(vk, g.rocketBody);
        DestroyMesh(vk, g.lod1Mesh);
        DestroyMesh(vk, g.lod2Mesh);
        DestroyMesh(vk, m_gpuDetachedWing[i]);
        DestroyMesh(vk, m_gpuDetachedTail[i]);
    }

    DestroyMesh(vk, m_gpuDebrisCowling);
    DestroyMesh(vk, m_gpuDebrisPropBlade);
    DestroyMesh(vk, m_gpuDebrisEngineBlock);
    DestroyMesh(vk, m_gpuDebrisMetalShard);
    DestroyMesh(vk, m_gpuActiveRocket);
    DestroyMesh(vk, m_gpuTracerBolt);
    DestroyMesh(vk, m_gpuTerrain);
    DestroyMesh(vk, m_gpuRunway);
    DestroyMesh(vk, m_gpuOcean);
    DestroyMesh(vk, m_gpuWindsockPole);
    DestroyMesh(vk, m_gpuWindsockCone);
    DestroyMesh(vk, m_gpuTree);
    for (auto& m : m_gpuScenery) DestroyMesh(vk, m);
}

} // namespace bw
