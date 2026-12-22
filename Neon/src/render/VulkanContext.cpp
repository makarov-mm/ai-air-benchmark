#include "VulkanRenderer.h"
#include <fstream>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <iostream>

namespace bw {

namespace {

VKAPI_ATTR VkBool32 VKAPI_CALL DebugCallback(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT /*type*/,
    const VkDebugUtilsMessengerCallbackDataEXT* data,
    void* userData) {
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT && userData) {
            (*reinterpret_cast<uint32_t*>(userData))++;
        }
        std::string msg = std::string("[Vulkan] ") + (data && data->pMessage ? data->pMessage : "") + "\n";
        OutputDebugStringA(msg.c_str());
        std::fprintf(stderr, "%s", msg.c_str());
    }
    return VK_FALSE;
}

const char* PresentModeToStr(VkPresentModeKHR m) noexcept {
    switch (m) {
        case VK_PRESENT_MODE_IMMEDIATE_KHR:    return "IMMEDIATE";
        case VK_PRESENT_MODE_MAILBOX_KHR:      return "MAILBOX";
        case VK_PRESENT_MODE_FIFO_KHR:         return "FIFO";
        case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO_RELAXED";
        default:                               return "OTHER";
    }
}

} // namespace

VulkanRenderer::~VulkanRenderer() {
    Shutdown();
}

bool VulkanRenderer::Initialize(HWND hwnd, int width, int height, const std::string& shaderDir,
                                const World& world, bool uncappedPresent, RenderQualitySettings quality) {
    m_hwnd = hwnd;
    m_shaderDir = shaderDir;
    m_uncappedPresent = uncappedPresent;
    m_quality = quality;
    m_shadowRes = (quality.shadowQuality >= 2) ? 2048u : (quality.shadowQuality == 1 ? 1024u : 512u);
    m_pendingWidth = std::max(1, width);
    m_pendingHeight = std::max(1, height);

    if (!CreateInstance()) return false;
    if (!CreateSurface(hwnd)) return false;
    if (!PickPhysicalDevice()) return false;
    if (!CreateLogicalDevice()) return false;
    if (!CreateCommandAndSyncObjects()) return false;
    if (!CreateSamplers()) return false;
    if (!CreateDescriptorLayoutsAndPool()) return false;
    if (!CreateSwapchain(m_pendingWidth, m_pendingHeight)) return false;
    if (!CreateRenderPasses()) return false;
    if (!CreateShadowResources()) return false;
    if (!CreateCubemapResources()) return false;
    if (!CreateScreenTargets()) return false;
    if (!UploadWorldAndAssets(world)) return false;
    UpdateGlobalDescriptorSets();
    UpdateScreenDescriptorSets();
    if (!CreatePipelines()) return false;

    m_needFullCubemapRefresh = true;
    m_historyResetPending = true;
    return true;
}

void VulkanRenderer::Shutdown() {
    if (m_device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(m_device);
    }

    auto DestroyPipe = [&](VkPipeline& p) { if (p) { vkDestroyPipeline(m_device, p, nullptr); p = VK_NULL_HANDLE; } };
    auto DestroyLayout = [&](VkPipelineLayout& l) { if (l) { vkDestroyPipelineLayout(m_device, l, nullptr); l = VK_NULL_HANDLE; } };
    auto DestroyRP = [&](VkRenderPass& r) { if (r) { vkDestroyRenderPass(m_device, r, nullptr); r = VK_NULL_HANDLE; } };

    if (m_device != VK_NULL_HANDLE) {
        DestroyPipe(m_shadowPipe); DestroyPipe(m_skyPipe); DestroyPipe(m_skyCubePipe);
        DestroyPipe(m_pbrPipe); DestroyPipe(m_pbrCubePipe); DestroyPipe(m_terrainPipe); DestroyPipe(m_terrainCubePipe);
        DestroyPipe(m_oceanPipe); DestroyPipe(m_oceanCubePipe); DestroyPipe(m_depthDownPipe);
        DestroyPipe(m_cloudPipe); DestroyPipe(m_cloudCompPipe); DestroyPipe(m_transPipe); DestroyPipe(m_transAddPipe);
        DestroyPipe(m_bloomBrightPipe); DestroyPipe(m_bloomBlurPipe); DestroyPipe(m_postComposePipe); DestroyPipe(m_hudPipe);

        DestroyLayout(m_meshPipeLayout); DestroyLayout(m_shadowPipeLayout); DestroyLayout(m_skyPipeLayout);
        DestroyLayout(m_transPipeLayout); DestroyLayout(m_cloudPipeLayout); DestroyLayout(m_singlePostLayout);
        DestroyLayout(m_postComposeLayout); DestroyLayout(m_hudPipeLayout);

        DestroySwapchainAndScreenTargets();
        DestroyShadowResources();

        for (int i = 0; i < 6; ++i) {
            if (m_envFaceFBs[i]) { vkDestroyFramebuffer(m_device, m_envFaceFBs[i], nullptr); m_envFaceFBs[i] = VK_NULL_HANDLE; }
            if (m_envFaceViews[i]) { vkDestroyImageView(m_device, m_envFaceViews[i], nullptr); m_envFaceViews[i] = VK_NULL_HANDLE; }
            DestroyBuffer(m_cubeUBOs[i]);
        }
        DestroyImage(m_envCubeImg);
        DestroyImage(m_envCubeDepth);

        DestroyRP(m_shadowPass); DestroyRP(m_cubemapPass); DestroyRP(m_hdrOpaquePass);
        DestroyRP(m_depthDownPass); DestroyRP(m_cloudPass); DestroyRP(m_hdrTransPass);
        DestroyRP(m_bloomPass); DestroyRP(m_finalPass);

        auto DestroyGpuMesh = [&](GpuMesh& gm) { DestroyBuffer(gm.vb); DestroyBuffer(gm.ib); gm.indexCount = 0; };
        for (auto& am : m_aircraftModels) {
            for (auto& p : am.parts) DestroyGpuMesh(p);
            DestroyGpuMesh(am.lod1);
        }
        for (auto& tc : m_terrainChunks) DestroyGpuMesh(tc.mesh);
        m_terrainChunks.clear();
        DestroyGpuMesh(m_runwayMesh);
        DestroyGpuMesh(m_apronMesh);
        DestroyGpuMesh(m_oceanMesh);
        DestroyGpuMesh(m_windsockClothMesh);
        for (auto& pm : m_propMeshes) DestroyGpuMesh(pm);
        for (auto& dm : m_debrisMeshes) DestroyGpuMesh(dm);

        auto DestroyMat = [&](GpuMaterial& gm) { DestroyImage(gm.albedo); DestroyImage(gm.normal); DestroyImage(gm.orm); };
        DestroyMat(m_matKestrel); DestroyMat(m_matViper); DestroyMat(m_matManta);
        DestroyMat(m_matRunway); DestroyMat(m_matWorldDetail);
        DestroyImage(m_cloudNoise3D);
        DestroyImage(m_particleTex);
        DestroyImage(m_fontTex);

        if (m_descPool) { vkDestroyDescriptorPool(m_device, m_descPool, nullptr); m_descPool = VK_NULL_HANDLE; }
        if (m_globalSetLayout) { vkDestroyDescriptorSetLayout(m_device, m_globalSetLayout, nullptr); m_globalSetLayout = VK_NULL_HANDLE; }
        if (m_materialSetLayout) { vkDestroyDescriptorSetLayout(m_device, m_materialSetLayout, nullptr); m_materialSetLayout = VK_NULL_HANDLE; }
        if (m_postSetLayout) { vkDestroyDescriptorSetLayout(m_device, m_postSetLayout, nullptr); m_postSetLayout = VK_NULL_HANDLE; }
        if (m_singleTexSetLayout) { vkDestroyDescriptorSetLayout(m_device, m_singleTexSetLayout, nullptr); m_singleTexSetLayout = VK_NULL_HANDLE; }

        if (m_samplerLinearRepeat) { vkDestroySampler(m_device, m_samplerLinearRepeat, nullptr); m_samplerLinearRepeat = VK_NULL_HANDLE; }
        if (m_samplerLinearClamp) { vkDestroySampler(m_device, m_samplerLinearClamp, nullptr); m_samplerLinearClamp = VK_NULL_HANDLE; }
        if (m_samplerShadow) { vkDestroySampler(m_device, m_samplerShadow, nullptr); m_samplerShadow = VK_NULL_HANDLE; }
        if (m_samplerCube) { vkDestroySampler(m_device, m_samplerCube, nullptr); m_samplerCube = VK_NULL_HANDLE; }
        if (m_samplerNearestClamp) { vkDestroySampler(m_device, m_samplerNearestClamp, nullptr); m_samplerNearestClamp = VK_NULL_HANDLE; }

        for (auto& f : m_frames) {
            DestroyBuffer(f.globalUBO);
            DestroyBuffer(f.dynTransVB);
            DestroyBuffer(f.dynHudVB);
            if (f.queryPool) { vkDestroyQueryPool(m_device, f.queryPool, nullptr); f.queryPool = VK_NULL_HANDLE; }
            if (f.inFlightFence) { vkDestroyFence(m_device, f.inFlightFence, nullptr); f.inFlightFence = VK_NULL_HANDLE; }
            if (f.imgAvailSem) { vkDestroySemaphore(m_device, f.imgAvailSem, nullptr); f.imgAvailSem = VK_NULL_HANDLE; }
            if (f.renderDoneSem) { vkDestroySemaphore(m_device, f.renderDoneSem, nullptr); f.renderDoneSem = VK_NULL_HANDLE; }
            if (f.cmdPool) { vkDestroyCommandPool(m_device, f.cmdPool, nullptr); f.cmdPool = VK_NULL_HANDLE; }
        }
        if (m_uploadCmdPool) { vkDestroyCommandPool(m_device, m_uploadCmdPool, nullptr); m_uploadCmdPool = VK_NULL_HANDLE; }

        vkDestroyDevice(m_device, nullptr);
        m_device = VK_NULL_HANDLE;
    }

    if (m_surface != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
        m_surface = VK_NULL_HANDLE;
    }
    if (m_debugMessenger != VK_NULL_HANDLE && m_instance != VK_NULL_HANDLE) {
        auto fn = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(m_instance, "vkDestroyDebugUtilsMessengerEXT"));
        if (fn) fn(m_instance, m_debugMessenger, nullptr);
        m_debugMessenger = VK_NULL_HANDLE;
    }
    if (m_instance != VK_NULL_HANDLE) {
        vkDestroyInstance(m_instance, nullptr);
        m_instance = VK_NULL_HANDLE;
    }
}

bool VulkanRenderer::CreateInstance() {
    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "BREAKWATER";
    appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.pEngineName = "BreakwaterEngine";
    appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.apiVersion = VK_API_VERSION_1_3;

    std::vector<const char*> exts = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_KHR_WIN32_SURFACE_EXTENSION_NAME
    };
    std::vector<const char*> layers;

#if defined(_DEBUG)
    // Enable Vulkan validation layer in Debug when available (Release runs completely without SDK/layers!)
    uint32_t layerCount = 0;
    vkEnumerateInstanceLayerProperties(&layerCount, nullptr);
    std::vector<VkLayerProperties> avail(layerCount);
    vkEnumerateInstanceLayerProperties(&layerCount, avail.data());
    for (const auto& lp : avail) {
        if (std::strcmp(lp.layerName, "VK_LAYER_KHRONOS_validation") == 0) {
            layers.push_back("VK_LAYER_KHRONOS_validation");
            exts.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            m_validationEnabled = true;
            break;
        }
    }
#endif

    VkInstanceCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo = &appInfo;
    ci.enabledExtensionCount = static_cast<uint32_t>(exts.size());
    ci.ppEnabledExtensionNames = exts.data();
    ci.enabledLayerCount = static_cast<uint32_t>(layers.size());
    ci.ppEnabledLayerNames = layers.data();

    VkResult res = vkCreateInstance(&ci, nullptr, &m_instance);
    if (res != VK_SUCCESS) {
        m_lastError = "Failed to create Vulkan 1.3 instance (VkResult " + std::to_string(static_cast<int>(res)) + ")";
        return false;
    }

    if (m_validationEnabled) {
        VkDebugUtilsMessengerCreateInfoEXT dci{};
        dci.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
        dci.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                              VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        dci.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                          VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                          VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        dci.pfnUserCallback = DebugCallback;
        dci.pUserData = &m_validationErrors;
        auto fn = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(m_instance, "vkCreateDebugUtilsMessengerEXT"));
        if (fn) fn(m_instance, &dci, nullptr, &m_debugMessenger);
    }
    return true;
}

bool VulkanRenderer::CreateSurface(HWND hwnd) {
    VkWin32SurfaceCreateInfoKHR ci{};
    ci.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
    ci.hinstance = GetModuleHandleW(nullptr);
    ci.hwnd = hwnd;
    VkResult res = vkCreateWin32SurfaceKHR(m_instance, &ci, nullptr, &m_surface);
    if (res != VK_SUCCESS) {
        m_lastError = "Failed to create Win32 Vulkan surface (VkResult " + std::to_string(static_cast<int>(res)) + ")";
        return false;
    }
    return true;
}

bool VulkanRenderer::PickPhysicalDevice() {
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(m_instance, &count, nullptr);
    if (count == 0) {
        m_lastError = "No Vulkan-compatible GPU devices found.";
        return false;
    }
    std::vector<VkPhysicalDevice> devs(count);
    vkEnumeratePhysicalDevices(m_instance, &count, devs.data());

    int bestScore = -1;
    for (VkPhysicalDevice pd : devs) {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(pd, &props);

        // Find graphics + present queue family
        uint32_t qCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qCount, nullptr);
        std::vector<VkQueueFamilyProperties> qProps(qCount);
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qCount, qProps.data());

        int gfxIdx = -1, presIdx = -1;
        for (uint32_t i = 0; i < qCount; ++i) {
            if (qProps[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) gfxIdx = static_cast<int>(i);
            VkBool32 sup = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(pd, i, m_surface, &sup);
            if (sup) presIdx = static_cast<int>(i);
            if (gfxIdx >= 0 && gfxIdx == presIdx) break;
        }
        if (gfxIdx < 0 || presIdx < 0) continue;

        // Check swapchain extension
        uint32_t extCount = 0;
        vkEnumerateDeviceExtensionProperties(pd, nullptr, &extCount, nullptr);
        std::vector<VkExtensionProperties> exts(extCount);
        vkEnumerateDeviceExtensionProperties(pd, nullptr, &extCount, exts.data());
        bool hasSwap = false;
        for (const auto& e : exts) {
            if (std::strcmp(e.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) { hasSwap = true; break; }
        }
        if (!hasSwap) continue;

        int score = 100;
        if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) score += 10000;
        else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) score += 500;
        if (props.apiVersion >= VK_API_VERSION_1_3) score += 2000;

        if (score > bestScore) {
            bestScore = score;
            m_physDevice = pd;
            m_gfxQueueFamily = static_cast<uint32_t>(gfxIdx);
            m_presentQueueFamily = static_cast<uint32_t>(presIdx);
            m_deviceName = props.deviceName;
            m_timestampPeriodNs = props.limits.timestampPeriod;
            m_timestampsSupported = (props.limits.timestampComputeAndGraphics == VK_TRUE) &&
                                    (qProps[m_gfxQueueFamily].timestampValidBits > 0);
            m_maxAnisotropy = std::min(16.0f, props.limits.maxSamplerAnisotropy);

            uint32_t dv = props.driverVersion;
            m_driverVersionStr = std::to_string(VK_API_VERSION_MAJOR(props.apiVersion)) + "." +
                                 std::to_string(VK_API_VERSION_MINOR(props.apiVersion)) + "." +
                                 std::to_string(VK_API_VERSION_PATCH(props.apiVersion)) +
                                 " (driver " + std::to_string((dv >> 22) & 0x3FF) + "." +
                                 std::to_string((dv >> 14) & 0xFF) + ")";
        }
    }

    if (m_physDevice == VK_NULL_HANDLE) {
        m_lastError = "No suitable Vulkan physical device with graphics and presentation support found.";
        return false;
    }
    return true;
}

bool VulkanRenderer::CreateLogicalDevice() {
    float prio = 1.0f;
    std::vector<VkDeviceQueueCreateInfo> qInfos;
    VkDeviceQueueCreateInfo qG{};
    qG.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qG.queueFamilyIndex = m_gfxQueueFamily;
    qG.queueCount = 1;
    qG.pQueuePriorities = &prio;
    qInfos.push_back(qG);
    if (m_presentQueueFamily != m_gfxQueueFamily) {
        VkDeviceQueueCreateInfo qP{};
        qP.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        qP.queueFamilyIndex = m_presentQueueFamily;
        qP.queueCount = 1;
        qP.pQueuePriorities = &prio;
        qInfos.push_back(qP);
    }

    VkPhysicalDeviceFeatures supported{};
    vkGetPhysicalDeviceFeatures(m_physDevice, &supported);
    VkPhysicalDeviceFeatures enabled{};
    if (supported.samplerAnisotropy) enabled.samplerAnisotropy = VK_TRUE;

    VkPhysicalDeviceVulkan13Features feat13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    feat13.shaderDemoteToHelperInvocation = VK_TRUE;

    const char* devExts[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    VkDeviceCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    ci.pNext = &feat13;
    ci.queueCreateInfoCount = static_cast<uint32_t>(qInfos.size());
    ci.pQueueCreateInfos = qInfos.data();
    ci.enabledExtensionCount = 1;
    ci.ppEnabledExtensionNames = devExts;
    ci.pEnabledFeatures = &enabled;

    VkResult res = vkCreateDevice(m_physDevice, &ci, nullptr, &m_device);
    if (res != VK_SUCCESS) {
        m_lastError = "Failed to create Vulkan logical device (VkResult " + std::to_string(static_cast<int>(res)) + ")";
        return false;
    }

    vkGetDeviceQueue(m_device, m_gfxQueueFamily, 0, &m_gfxQueue);
    vkGetDeviceQueue(m_device, m_presentQueueFamily, 0, &m_presentQueue);
    return true;
}

uint32_t VulkanRenderer::FindMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags props) const {
    VkPhysicalDeviceMemoryProperties mp{};
    vkGetPhysicalDeviceMemoryProperties(m_physDevice, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
        if ((typeFilter & (1u << i)) && (mp.memoryTypes[i].propertyFlags & props) == props) {
            return i;
        }
    }
    return 0;
}

bool VulkanRenderer::CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props, GpuBuffer& out, bool map) {
    out.size = size;
    VkBufferCreateInfo bci{};
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = std::max<VkDeviceSize>(16, size);
    bci.usage = usage;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(m_device, &bci, nullptr, &out.buffer) != VK_SUCCESS) return false;

    VkMemoryRequirements mr{};
    vkGetBufferMemoryRequirements(m_device, out.buffer, &mr);

    VkMemoryAllocateInfo mai{};
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = mr.size;
    mai.memoryTypeIndex = FindMemoryType(mr.memoryTypeBits, props);
    if (vkAllocateMemory(m_device, &mai, nullptr, &out.memory) != VK_SUCCESS) return false;
    vkBindBufferMemory(m_device, out.buffer, out.memory, 0);

    if (map) {
        vkMapMemory(m_device, out.memory, 0, bci.size, 0, &out.mapped);
    }
    return true;
}

void VulkanRenderer::DestroyBuffer(GpuBuffer& b) {
    if (b.mapped && b.memory) { vkUnmapMemory(m_device, b.memory); b.mapped = nullptr; }
    if (b.buffer) { vkDestroyBuffer(m_device, b.buffer, nullptr); b.buffer = VK_NULL_HANDLE; }
    if (b.memory) { vkFreeMemory(m_device, b.memory, nullptr); b.memory = VK_NULL_HANDLE; }
    b.size = 0;
}

bool VulkanRenderer::CreateImage(uint32_t w, uint32_t h, uint32_t depth, uint32_t mips, uint32_t layers,
                                 VkFormat fmt, VkImageTiling tiling, VkImageUsageFlags usage, VkImageCreateFlags flags,
                                 VkImageViewType viewType, VkImageAspectFlags aspect, GpuImage& out) {
    out.width = w; out.height = h; out.mipLevels = mips; out.layers = layers; out.format = fmt;
    VkImageCreateInfo ici{};
    ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ici.flags = flags;
    ici.imageType = (depth > 1) ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    ici.format = fmt;
    ici.extent = {w, h, depth};
    ici.mipLevels = mips;
    ici.arrayLayers = layers;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = tiling;
    ici.usage = usage;
    ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(m_device, &ici, nullptr, &out.image) != VK_SUCCESS) return false;

    VkMemoryRequirements mr{};
    vkGetImageMemoryRequirements(m_device, out.image, &mr);
    VkMemoryAllocateInfo mai{};
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = mr.size;
    mai.memoryTypeIndex = FindMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(m_device, &mai, nullptr, &out.memory) != VK_SUCCESS) return false;
    vkBindImageMemory(m_device, out.image, out.memory, 0);

    VkImageViewCreateInfo vci{};
    vci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    vci.image = out.image;
    vci.viewType = viewType;
    vci.format = fmt;
    vci.subresourceRange.aspectMask = aspect;
    vci.subresourceRange.baseMipLevel = 0;
    vci.subresourceRange.levelCount = mips;
    vci.subresourceRange.baseArrayLayer = 0;
    vci.subresourceRange.layerCount = layers;
    if (vkCreateImageView(m_device, &vci, nullptr, &out.view) != VK_SUCCESS) return false;
    return true;
}

void VulkanRenderer::DestroyImage(GpuImage& img) {
    if (img.view)   { vkDestroyImageView(m_device, img.view, nullptr); img.view = VK_NULL_HANDLE; }
    if (img.image)  { vkDestroyImage(m_device, img.image, nullptr); img.image = VK_NULL_HANDLE; }
    if (img.memory) { vkFreeMemory(m_device, img.memory, nullptr); img.memory = VK_NULL_HANDLE; }
}

VkCommandBuffer VulkanRenderer::BeginSingleTimeCommands() {
    VkCommandBufferAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool = m_uploadCmdPool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(m_device, &ai, &cmd);
    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);
    return cmd;
}

void VulkanRenderer::EndSingleTimeCommands(VkCommandBuffer cmd) {
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    VkFence fence = VK_NULL_HANDLE;
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    vkCreateFence(m_device, &fci, nullptr, &fence);
    vkQueueSubmit(m_gfxQueue, 1, &si, fence);
    vkWaitForFences(m_device, 1, &fence, VK_TRUE, UINT64_MAX);
    vkDestroyFence(m_device, fence, nullptr);
    vkFreeCommandBuffers(m_device, m_uploadCmdPool, 1, &cmd);
}

void VulkanRenderer::TransitionImageLayout(VkCommandBuffer cmd, VkImage img, VkImageAspectFlags aspect,
                                           VkImageLayout oldL, VkImageLayout newL,
                                           uint32_t baseMip, uint32_t mipCount,
                                           uint32_t baseLayer, uint32_t layerCount) {
    VkImageMemoryBarrier b{};
    b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    b.oldLayout = oldL;
    b.newLayout = newL;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange = {aspect, baseMip, mipCount, baseLayer, layerCount};
    b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &b);
}

bool VulkanRenderer::CreateCommandAndSyncObjects() {
    VkCommandPoolCreateInfo pci{};
    pci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pci.queueFamilyIndex = m_gfxQueueFamily;
    pci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    if (vkCreateCommandPool(m_device, &pci, nullptr, &m_uploadCmdPool) != VK_SUCCESS) return false;

    for (uint32_t i = 0; i < kFramesInFlight; ++i) {
        auto& f = m_frames[i];
        VkCommandPoolCreateInfo fpci{};
        fpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        fpci.queueFamilyIndex = m_gfxQueueFamily;
        fpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        if (vkCreateCommandPool(m_device, &fpci, nullptr, &f.cmdPool) != VK_SUCCESS) return false;

        VkCommandBufferAllocateInfo cbai{};
        cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cbai.commandPool = f.cmdPool;
        cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cbai.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(m_device, &cbai, &f.cmd) != VK_SUCCESS) return false;

        VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        if (vkCreateSemaphore(m_device, &sci, nullptr, &f.imgAvailSem) != VK_SUCCESS) return false;
        if (vkCreateSemaphore(m_device, &sci, nullptr, &f.renderDoneSem) != VK_SUCCESS) return false;
        if (vkCreateFence(m_device, &fci, nullptr, &f.inFlightFence) != VK_SUCCESS) return false;

        if (m_timestampsSupported) {
            VkQueryPoolCreateInfo qci{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qci.queryType = VK_QUERY_TYPE_TIMESTAMP;
            qci.queryCount = 2;
            vkCreateQueryPool(m_device, &qci, nullptr, &f.queryPool);
        }

        // Reusable mapped dynamic buffers (zero per-frame allocations!)
        if (!CreateBuffer(sizeof(GlobalUBOData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, f.globalUBO, true)) return false;
        if (!CreateBuffer(sizeof(Vertex) * 196608, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, f.dynTransVB, true)) return false;
        if (!CreateBuffer(sizeof(HudVertex) * 65536, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, f.dynHudVB, true)) return false;
    }
    return true;
}

bool VulkanRenderer::CreateSamplers() {
    auto MakeSampler = [&](VkFilter f, VkSamplerAddressMode addr, bool aniso, bool shadowCmp, VkSampler& out) -> bool {
        VkSamplerCreateInfo ci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        ci.magFilter = f;
        ci.minFilter = f;
        ci.mipmapMode = (f == VK_FILTER_LINEAR) ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        ci.addressModeU = addr;
        ci.addressModeV = addr;
        ci.addressModeW = addr;
        ci.anisotropyEnable = aniso ? VK_TRUE : VK_FALSE;
        ci.maxAnisotropy = aniso ? m_maxAnisotropy : 1.0f;
        ci.compareEnable = shadowCmp ? VK_TRUE : VK_FALSE;
        ci.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        ci.maxLod = 12.0f;
        ci.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
        return vkCreateSampler(m_device, &ci, nullptr, &out) == VK_SUCCESS;
    };

    if (!MakeSampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT, true, false, m_samplerLinearRepeat)) return false;
    if (!MakeSampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, false, false, m_samplerLinearClamp)) return false;
    if (!MakeSampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, false, true, m_samplerShadow)) return false;
    if (!MakeSampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, false, false, m_samplerCube)) return false;
    if (!MakeSampler(VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, false, false, m_samplerNearestClamp)) return false;
    return true;
}

bool VulkanRenderer::CreateDescriptorLayoutsAndPool() {
    // Set 0: Global UBO + shadowMap + envCubemap + cloudNoise3D + particleTex
    VkDescriptorSetLayoutBinding gBinds[5] = {};
    gBinds[0] = {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    gBinds[1] = {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    gBinds[2] = {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    gBinds[3] = {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    gBinds[4] = {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo gci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 5, gBinds};
    if (vkCreateDescriptorSetLayout(m_device, &gci, nullptr, &m_globalSetLayout) != VK_SUCCESS) return false;

    // 3-sampler layout (Materials & Cloud pass & Cloud Composite)
    VkDescriptorSetLayoutBinding mBinds[3] = {};
    for (uint32_t i = 0; i < 3; ++i) mBinds[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo mci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 3, mBinds};
    if (vkCreateDescriptorSetLayout(m_device, &mci, nullptr, &m_materialSetLayout) != VK_SUCCESS) return false;

    // 4-sampler layout (Post compose)
    VkDescriptorSetLayoutBinding pBinds[4] = {};
    for (uint32_t i = 0; i < 4; ++i) pBinds[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo pci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 4, pBinds};
    if (vkCreateDescriptorSetLayout(m_device, &pci, nullptr, &m_postSetLayout) != VK_SUCCESS) return false;

    // 1-sampler layout (HUD font, depth downsample, bloom bright/blur, transparent scene depth)
    VkDescriptorSetLayoutBinding sBind = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo sci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &sBind};
    if (vkCreateDescriptorSetLayout(m_device, &sci, nullptr, &m_singleTexSetLayout) != VK_SUCCESS) return false;

    VkDescriptorPoolSize sizes[2] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 32},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 128}
    };
    VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpci.maxSets = 64;
    dpci.poolSizeCount = 2;
    dpci.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(m_device, &dpci, nullptr, &m_descPool) != VK_SUCCESS) return false;

    auto AllocSet = [&](VkDescriptorSetLayout layout, VkDescriptorSet& out) -> bool {
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, m_descPool, 1, &layout};
        return vkAllocateDescriptorSets(m_device, &ai, &out) == VK_SUCCESS;
    };

    for (uint32_t i = 0; i < kFramesInFlight; ++i) {
        if (!AllocSet(m_globalSetLayout, m_frames[i].globalDescSet)) return false;
    }
    for (int i = 0; i < 6; ++i) {
        if (!AllocSet(m_globalSetLayout, m_cubeGlobalDescSets[i])) return false;
    }
    if (!AllocSet(m_materialSetLayout, m_matKestrel.descSet)) return false;
    if (!AllocSet(m_materialSetLayout, m_matViper.descSet)) return false;
    if (!AllocSet(m_materialSetLayout, m_matManta.descSet)) return false;
    if (!AllocSet(m_materialSetLayout, m_matRunway.descSet)) return false;
    if (!AllocSet(m_materialSetLayout, m_matWorldDetail.descSet)) return false;
    if (!AllocSet(m_singleTexSetLayout, m_fontDescSet)) return false;
    if (!AllocSet(m_singleTexSetLayout, m_sceneDepthOnlyDesc)) return false;
    if (!AllocSet(m_singleTexSetLayout, m_hdrColorOnlyDesc)) return false;
    for (int i = 0; i < 2; ++i) {
        if (!AllocSet(m_materialSetLayout, m_cloudPassDesc[i])) return false;
        if (!AllocSet(m_materialSetLayout, m_cloudCompDesc[i])) return false;
        if (!AllocSet(m_singleTexSetLayout, m_bloomOnlyDesc[i])) return false;
        if (!AllocSet(m_postSetLayout, m_postComposeDesc[i])) return false;
    }
    return true;
}

bool VulkanRenderer::CreateSwapchain(int reqW, int reqH) {
    VkSurfaceCapabilitiesKHR caps{};
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_physDevice, m_surface, &caps);
    if (caps.maxImageExtent.width == 0 || caps.maxImageExtent.height == 0) return false;

    if (caps.currentExtent.width != UINT32_MAX) {
        m_swapExtent = caps.currentExtent;
    } else {
        m_swapExtent.width  = std::clamp(static_cast<uint32_t>(reqW), caps.minImageExtent.width, caps.maxImageExtent.width);
        m_swapExtent.height = std::clamp(static_cast<uint32_t>(reqH), caps.minImageExtent.height, caps.maxImageExtent.height);
    }

    // Choose B8G8R8A8_UNORM so ACES->sRGB gamma & crisp HUD match 1:1 without double-gamma!
    uint32_t fmtCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_physDevice, m_surface, &fmtCount, nullptr);
    std::vector<VkSurfaceFormatKHR> fmts(fmtCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_physDevice, m_surface, &fmtCount, fmts.data());
    VkSurfaceFormatKHR chosen = fmts[0];
    for (const auto& f : fmts) {
        if (f.format == VK_FORMAT_B8G8R8A8_UNORM && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosen = f; break;
        }
    }
    m_swapFormat = chosen.format;

    // Choose presentation mode (uncapped IMMEDIATE/MAILBOX for --benchmark, MAILBOX/FIFO for normal play)
    uint32_t pmCount = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(m_physDevice, m_surface, &pmCount, nullptr);
    std::vector<VkPresentModeKHR> pms(pmCount);
    vkGetPhysicalDeviceSurfacePresentModesKHR(m_physDevice, m_surface, &pmCount, pms.data());

    VkPresentModeKHR chosenPM = VK_PRESENT_MODE_FIFO_KHR;
    auto HasPM = [&](VkPresentModeKHR target) {
        return std::find(pms.begin(), pms.end(), target) != pms.end();
    };
    if (m_uncappedPresent) {
        if (HasPM(VK_PRESENT_MODE_IMMEDIATE_KHR)) chosenPM = VK_PRESENT_MODE_IMMEDIATE_KHR;
        else if (HasPM(VK_PRESENT_MODE_MAILBOX_KHR)) chosenPM = VK_PRESENT_MODE_MAILBOX_KHR;
    } else {
        if (HasPM(VK_PRESENT_MODE_MAILBOX_KHR)) chosenPM = VK_PRESENT_MODE_MAILBOX_KHR;
        else chosenPM = VK_PRESENT_MODE_FIFO_KHR;
    }
    m_presentModeName = PresentModeToStr(chosenPM);

    uint32_t imgCount = std::max(caps.minImageCount + 1, 3u);
    if (caps.maxImageCount > 0 && imgCount > caps.maxImageCount) imgCount = caps.maxImageCount;

    VkSwapchainCreateInfoKHR sci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    sci.surface = m_surface;
    sci.minImageCount = imgCount;
    sci.imageFormat = chosen.format;
    sci.imageColorSpace = chosen.colorSpace;
    sci.imageExtent = m_swapExtent;
    sci.imageArrayLayers = 1;
    sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    uint32_t qFams[2] = {m_gfxQueueFamily, m_presentQueueFamily};
    if (m_gfxQueueFamily != m_presentQueueFamily) {
        sci.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        sci.queueFamilyIndexCount = 2;
        sci.pQueueFamilyIndices = qFams;
    } else {
        sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }
    sci.preTransform = caps.currentTransform;
    sci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    sci.presentMode = chosenPM;
    sci.clipped = VK_TRUE;

    if (vkCreateSwapchainKHR(m_device, &sci, nullptr, &m_swapchain) != VK_SUCCESS) {
        m_lastError = "Failed to create Vulkan swapchain.";
        return false;
    }

    uint32_t realCount = 0;
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &realCount, nullptr);
    m_swapImages.resize(realCount);
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &realCount, m_swapImages.data());
    m_swapViews.resize(realCount);
    m_swapRenderDoneSems.resize(realCount, VK_NULL_HANDLE);
    VkSemaphoreCreateInfo semCi{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (uint32_t i = 0; i < realCount; ++i) {
        VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vci.image = m_swapImages[i];
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = m_swapFormat;
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (vkCreateImageView(m_device, &vci, nullptr, &m_swapViews[i]) != VK_SUCCESS) return false;
        if (vkCreateSemaphore(m_device, &semCi, nullptr, &m_swapRenderDoneSems[i]) != VK_SUCCESS) return false;
    }
    return true;
}

void VulkanRenderer::DestroySwapchainAndScreenTargets() {
    for (auto fb : m_finalFBs) if (fb) vkDestroyFramebuffer(m_device, fb, nullptr);
    m_finalFBs.clear();
    for (auto s : m_swapRenderDoneSems) if (s) vkDestroySemaphore(m_device, s, nullptr);
    m_swapRenderDoneSems.clear();
    for (auto v : m_swapViews) if (v) vkDestroyImageView(m_device, v, nullptr);
    m_swapViews.clear();
    m_swapImages.clear();
    if (m_swapchain) { vkDestroySwapchainKHR(m_device, m_swapchain, nullptr); m_swapchain = VK_NULL_HANDLE; }

    if (m_hdrOpaqueFB) { vkDestroyFramebuffer(m_device, m_hdrOpaqueFB, nullptr); m_hdrOpaqueFB = VK_NULL_HANDLE; }
    if (m_hdrTransFB)  { vkDestroyFramebuffer(m_device, m_hdrTransFB, nullptr);  m_hdrTransFB = VK_NULL_HANDLE; }
    DestroyImage(m_hdrColor);
    DestroyImage(m_sceneDepth);

    for (int i = 0; i < 2; ++i) {
        if (m_depthDownFB[i]) { vkDestroyFramebuffer(m_device, m_depthDownFB[i], nullptr); m_depthDownFB[i] = VK_NULL_HANDLE; }
        if (m_cloudFB[i])     { vkDestroyFramebuffer(m_device, m_cloudFB[i], nullptr);     m_cloudFB[i] = VK_NULL_HANDLE; }
        if (m_bloomFB[i])     { vkDestroyFramebuffer(m_device, m_bloomFB[i], nullptr);     m_bloomFB[i] = VK_NULL_HANDLE; }
        DestroyImage(m_halfDepth[i]);
        DestroyImage(m_cloudImg[i]);
        DestroyImage(m_bloomImg[i]);
    }
}

void VulkanRenderer::DestroyShadowResources() {
    for (int i = 0; i < 4; ++i) {
        if (m_shadowFBs[i]) { vkDestroyFramebuffer(m_device, m_shadowFBs[i], nullptr); m_shadowFBs[i] = VK_NULL_HANDLE; }
        if (m_shadowLayerViews[i]) { vkDestroyImageView(m_device, m_shadowLayerViews[i], nullptr); m_shadowLayerViews[i] = VK_NULL_HANDLE; }
    }
    DestroyImage(m_shadowImg);
}

bool VulkanRenderer::CreateShadowResources() {
    DestroyShadowResources();
    if (!CreateImage(m_shadowRes, m_shadowRes, 1, 1, 4, VK_FORMAT_D32_SFLOAT, VK_IMAGE_TILING_OPTIMAL,
                     VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 0,
                     VK_IMAGE_VIEW_TYPE_2D_ARRAY, VK_IMAGE_ASPECT_DEPTH_BIT, m_shadowImg)) return false;

    for (uint32_t i = 0; i < 4; ++i) {
        VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vci.image = m_shadowImg.image;
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = VK_FORMAT_D32_SFLOAT;
        vci.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, i, 1};
        if (vkCreateImageView(m_device, &vci, nullptr, &m_shadowLayerViews[i]) != VK_SUCCESS) return false;

        VkFramebufferCreateInfo fbci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fbci.renderPass = m_shadowPass;
        fbci.attachmentCount = 1;
        fbci.pAttachments = &m_shadowLayerViews[i];
        fbci.width = m_shadowRes;
        fbci.height = m_shadowRes;
        fbci.layers = 1;
        if (vkCreateFramebuffer(m_device, &fbci, nullptr, &m_shadowFBs[i]) != VK_SUCCESS) return false;
    }

    VkCommandBuffer cmd = BeginSingleTimeCommands();
    TransitionImageLayout(cmd, m_shadowImg.image, VK_IMAGE_ASPECT_DEPTH_BIT,
                          VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, 0, 1, 0, 4);
    EndSingleTimeCommands(cmd);
    return true;
}

bool VulkanRenderer::CreateCubemapResources() {
    if (!CreateImage(kCubeSize, kCubeSize, 1, kCubeMips, 6, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_TILING_OPTIMAL,
                     VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                     VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                     VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT, VK_IMAGE_VIEW_TYPE_CUBE, VK_IMAGE_ASPECT_COLOR_BIT, m_envCubeImg)) return false;

    if (!CreateImage(kCubeSize, kCubeSize, 1, 1, 1, VK_FORMAT_D32_SFLOAT, VK_IMAGE_TILING_OPTIMAL,
                     VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, 0,
                     VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_DEPTH_BIT, m_envCubeDepth)) return false;

    for (uint32_t f = 0; f < 6; ++f) {
        VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vci.image = m_envCubeImg.image;
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = VK_FORMAT_R16G16B16A16_SFLOAT;
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, f, 1};
        if (vkCreateImageView(m_device, &vci, nullptr, &m_envFaceViews[f]) != VK_SUCCESS) return false;

        VkImageView atts[2] = {m_envFaceViews[f], m_envCubeDepth.view};
        VkFramebufferCreateInfo fbci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fbci.renderPass = m_cubemapPass;
        fbci.attachmentCount = 2;
        fbci.pAttachments = atts;
        fbci.width = kCubeSize;
        fbci.height = kCubeSize;
        fbci.layers = 1;
        if (vkCreateFramebuffer(m_device, &fbci, nullptr, &m_envFaceFBs[f]) != VK_SUCCESS) return false;

        if (!CreateBuffer(sizeof(GlobalUBOData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, m_cubeUBOs[f], true)) return false;
    }

    VkCommandBuffer cmd = BeginSingleTimeCommands();
    TransitionImageLayout(cmd, m_envCubeImg.image, VK_IMAGE_ASPECT_COLOR_BIT,
                          VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, kCubeMips, 0, 6);
    EndSingleTimeCommands(cmd);
    return true;
}

bool VulkanRenderer::CreateScreenTargets() {
    uint32_t W = m_swapExtent.width;
    uint32_t H = m_swapExtent.height;
    m_halfW = std::max(1u, W / 2u);
    m_halfH = std::max(1u, H / 2u);
    m_bloomW = std::max(1u, W / 4u);
    m_bloomH = std::max(1u, H / 4u);

    if (!CreateImage(W, H, 1, 1, 1, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_TILING_OPTIMAL,
                     VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 0,
                     VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_COLOR_BIT, m_hdrColor)) return false;

    if (!CreateImage(W, H, 1, 1, 1, VK_FORMAT_D32_SFLOAT, VK_IMAGE_TILING_OPTIMAL,
                     VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 0,
                     VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_DEPTH_BIT, m_sceneDepth)) return false;

    {
        VkImageView atts[2] = {m_hdrColor.view, m_sceneDepth.view};
        VkFramebufferCreateInfo fbci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fbci.renderPass = m_hdrOpaquePass;
        fbci.attachmentCount = 2;
        fbci.pAttachments = atts;
        fbci.width = W; fbci.height = H; fbci.layers = 1;
        if (vkCreateFramebuffer(m_device, &fbci, nullptr, &m_hdrOpaqueFB) != VK_SUCCESS) return false;
        fbci.renderPass = m_hdrTransPass;
        if (vkCreateFramebuffer(m_device, &fbci, nullptr, &m_hdrTransFB) != VK_SUCCESS) return false;
    }

    for (int i = 0; i < 2; ++i) {
        if (!CreateImage(m_halfW, m_halfH, 1, 1, 1, VK_FORMAT_R32_SFLOAT, VK_IMAGE_TILING_OPTIMAL,
                         VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 0,
                         VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_COLOR_BIT, m_halfDepth[i])) return false;
        if (!CreateImage(m_halfW, m_halfH, 1, 1, 1, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_TILING_OPTIMAL,
                         VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 0,
                         VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_COLOR_BIT, m_cloudImg[i])) return false;
        if (!CreateImage(m_bloomW, m_bloomH, 1, 1, 1, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_TILING_OPTIMAL,
                         VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 0,
                         VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_COLOR_BIT, m_bloomImg[i])) return false;

        VkFramebufferCreateInfo dci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        dci.renderPass = m_depthDownPass; dci.attachmentCount = 1; dci.pAttachments = &m_halfDepth[i].view;
        dci.width = m_halfW; dci.height = m_halfH; dci.layers = 1;
        if (vkCreateFramebuffer(m_device, &dci, nullptr, &m_depthDownFB[i]) != VK_SUCCESS) return false;

        VkFramebufferCreateInfo cci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        cci.renderPass = m_cloudPass; cci.attachmentCount = 1; cci.pAttachments = &m_cloudImg[i].view;
        cci.width = m_halfW; cci.height = m_halfH; cci.layers = 1;
        if (vkCreateFramebuffer(m_device, &cci, nullptr, &m_cloudFB[i]) != VK_SUCCESS) return false;

        VkFramebufferCreateInfo bci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        bci.renderPass = m_bloomPass; bci.attachmentCount = 1; bci.pAttachments = &m_bloomImg[i].view;
        bci.width = m_bloomW; bci.height = m_bloomH; bci.layers = 1;
        if (vkCreateFramebuffer(m_device, &bci, nullptr, &m_bloomFB[i]) != VK_SUCCESS) return false;
    }

    m_finalFBs.resize(m_swapViews.size());
    for (size_t i = 0; i < m_swapViews.size(); ++i) {
        VkFramebufferCreateInfo fci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fci.renderPass = m_finalPass;
        fci.attachmentCount = 1;
        fci.pAttachments = &m_swapViews[i];
        fci.width = W; fci.height = H; fci.layers = 1;
        if (vkCreateFramebuffer(m_device, &fci, nullptr, &m_finalFBs[i]) != VK_SUCCESS) return false;
    }

    // Initialize history buffers into SHADER_READ_ONLY_OPTIMAL so Frame 0 validation is 100% clean!
    VkCommandBuffer cmd = BeginSingleTimeCommands();
    for (int i = 0; i < 2; ++i) {
        TransitionImageLayout(cmd, m_halfDepth[i].image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        TransitionImageLayout(cmd, m_cloudImg[i].image,  VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        TransitionImageLayout(cmd, m_bloomImg[i].image,  VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    EndSingleTimeCommands(cmd);
    return true;
}

bool VulkanRenderer::CreateRenderPasses() {
    // 1. Shadow depth-only pass
    {
        VkAttachmentDescription att{};
        att.format = VK_FORMAT_D32_SFLOAT;
        att.samples = VK_SAMPLE_COUNT_1_BIT;
        att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        att.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

        VkAttachmentReference dRef{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sp{};
        sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sp.pDepthStencilAttachment = &dRef;

        VkSubpassDependency dep{};
        dep.srcSubpass = 0; dep.dstSubpass = VK_SUBPASS_EXTERNAL;
        dep.srcStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dep.dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        dep.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dep.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

        VkRenderPassCreateInfo rpci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 1, &att, 1, &sp, 1, &dep};
        if (vkCreateRenderPass(m_device, &rpci, nullptr, &m_shadowPass) != VK_SUCCESS) return false;
    }

    // 2. Cubemap HDR face pass (ends in TRANSFER_SRC_OPTIMAL ready for mip blit!)
    {
        VkAttachmentDescription atts[2] = {};
        atts[0].format = VK_FORMAT_R16G16B16A16_SFLOAT;
        atts[0].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        atts[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        atts[0].finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;

        atts[1].format = VK_FORMAT_D32_SFLOAT;
        atts[1].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        atts[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        VkAttachmentReference cRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference dRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sp{};
        sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sp.colorAttachmentCount = 1; sp.pColorAttachments = &cRef; sp.pDepthStencilAttachment = &dRef;

        VkRenderPassCreateInfo rpci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 2, atts, 1, &sp, 0, nullptr};
        if (vkCreateRenderPass(m_device, &rpci, nullptr, &m_cubemapPass) != VK_SUCCESS) return false;
    }

    // 3. Main HDR Opaque Scene Pass (color stays COLOR_ATTACHMENT_OPTIMAL; depth transitions to DEPTH_STENCIL_READ_ONLY_OPTIMAL!)
    {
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
        atts[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

        VkAttachmentReference cRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference dRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sp{};
        sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sp.colorAttachmentCount = 1; sp.pColorAttachments = &cRef; sp.pDepthStencilAttachment = &dRef;

        VkSubpassDependency dep{};
        dep.srcSubpass = 0; dep.dstSubpass = VK_SUBPASS_EXTERNAL;
        dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dep.dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dep.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

        VkRenderPassCreateInfo rpci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 2, atts, 1, &sp, 1, &dep};
        if (vkCreateRenderPass(m_device, &rpci, nullptr, &m_hdrOpaquePass) != VK_SUCCESS) return false;
    }

    // 4. Single-color-target helper for depth downsample, clouds, and bloom
    auto MakeColorPass = [&](VkFormat fmt, VkImageLayout finalLayout, VkRenderPass& out) -> bool {
        VkAttachmentDescription att{};
        att.format = fmt;
        att.samples = VK_SAMPLE_COUNT_1_BIT;
        att.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        att.finalLayout = finalLayout;
        VkAttachmentReference cRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sp{};
        sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sp.colorAttachmentCount = 1; sp.pColorAttachments = &cRef;

        VkSubpassDependency dep{};
        dep.srcSubpass = 0; dep.dstSubpass = VK_SUBPASS_EXTERNAL;
        dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep.dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        dep.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        dep.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

        VkRenderPassCreateInfo rpci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 1, &att, 1, &sp, 1, &dep};
        return vkCreateRenderPass(m_device, &rpci, nullptr, &out) == VK_SUCCESS;
    };

    if (!MakeColorPass(VK_FORMAT_R32_SFLOAT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, m_depthDownPass)) return false;
    if (!MakeColorPass(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, m_cloudPass)) return false;
    if (!MakeColorPass(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, m_bloomPass)) return false;

    // 5. HDR Cloud Composite + Transparent Effects Pass (LOAD color, LOAD read-only depth for testing + sampling!)
    {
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
        atts[1].initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
        atts[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

        VkAttachmentReference cRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference dRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        VkSubpassDescription sp{};
        sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sp.colorAttachmentCount = 1; sp.pColorAttachments = &cRef; sp.pDepthStencilAttachment = &dRef;

        VkSubpassDependency dep{};
        dep.srcSubpass = 0; dep.dstSubpass = VK_SUBPASS_EXTERNAL;
        dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep.dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        dep.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        dep.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

        VkRenderPassCreateInfo rpci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 2, atts, 1, &sp, 1, &dep};
        if (vkCreateRenderPass(m_device, &rpci, nullptr, &m_hdrTransPass) != VK_SUCCESS) return false;
    }

    // 6. Final Swapchain Pass (Post-Process Compose + Crisp 2D HUD)
    if (!MakeColorPass(m_swapFormat, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, m_finalPass)) return false;
    return true;
}

VkShaderModule VulkanRenderer::LoadShaderModule(const std::string& filename) {
    std::string fullPath = m_shaderDir + "\\" + filename;
    std::ifstream f(fullPath, std::ios::binary | std::ios::ate);
    if (!f.is_open()) {
        m_lastError = "Failed to open compiled SPIR-V shader: " + fullPath;
        return VK_NULL_HANDLE;
    }
    size_t sz = static_cast<size_t>(f.tellg());
    std::vector<char> bytes(sz);
    f.seekg(0);
    f.read(bytes.data(), static_cast<std::streamsize>(sz));

    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = sz;
    ci.pCode = reinterpret_cast<const uint32_t*>(bytes.data());
    VkShaderModule mod = VK_NULL_HANDLE;
    if (vkCreateShaderModule(m_device, &ci, nullptr, &mod) != VK_SUCCESS) {
        m_lastError = "Failed to create VkShaderModule for: " + filename;
        return VK_NULL_HANDLE;
    }
    return mod;
}

bool VulkanRenderer::CreatePipelines() {
    auto MakeLayout = [&](std::initializer_list<VkDescriptorSetLayout> sets, uint32_t pcBytes,
                          VkShaderStageFlags pcStages, VkPipelineLayout& out) -> bool {
        VkPushConstantRange pcr{pcStages, 0, pcBytes};
        VkPipelineLayoutCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        ci.setLayoutCount = static_cast<uint32_t>(sets.size());
        ci.pSetLayouts = sets.size() ? sets.begin() : nullptr;
        ci.pushConstantRangeCount = (pcBytes > 0) ? 1u : 0u;
        ci.pPushConstantRanges = (pcBytes > 0) ? &pcr : nullptr;
        return vkCreatePipelineLayout(m_device, &ci, nullptr, &out) == VK_SUCCESS;
    };

    if (!MakeLayout({m_globalSetLayout, m_materialSetLayout}, sizeof(MeshPushConstants), VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, m_meshPipeLayout)) return false;
    if (!MakeLayout({}, sizeof(Mat4), VK_SHADER_STAGE_VERTEX_BIT, m_shadowPipeLayout)) return false;
    if (!MakeLayout({m_globalSetLayout}, 0, 0, m_skyPipeLayout)) return false;
    if (!MakeLayout({m_globalSetLayout, m_singleTexSetLayout}, sizeof(MeshPushConstants), VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, m_transPipeLayout)) return false;
    if (!MakeLayout({m_globalSetLayout, m_materialSetLayout}, 0, 0, m_cloudPipeLayout)) return false;
    if (!MakeLayout({m_globalSetLayout, m_singleTexSetLayout}, 16, VK_SHADER_STAGE_FRAGMENT_BIT, m_singlePostLayout)) return false;
    if (!MakeLayout({m_globalSetLayout, m_postSetLayout}, 0, 0, m_postComposeLayout)) return false;
    if (!MakeLayout({m_singleTexSetLayout}, 16, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, m_hudPipeLayout)) return false;

    // Load all compiled SPIR-V modules
    VkShaderModule sSkyV = LoadShaderModule("sky.vert.spv"), sSkyF = LoadShaderModule("sky.frag.spv");
    VkShaderModule sShdV = LoadShaderModule("shadow.vert.spv"), sShdF = LoadShaderModule("shadow.frag.spv");
    VkShaderModule sPbrV = LoadShaderModule("pbr.vert.spv"), sPbrF = LoadShaderModule("pbr.frag.spv");
    VkShaderModule sTerV = LoadShaderModule("terrain.vert.spv"), sTerF = LoadShaderModule("terrain.frag.spv");
    VkShaderModule sOcnV = LoadShaderModule("ocean.vert.spv"), sOcnF = LoadShaderModule("ocean.frag.spv");
    VkShaderModule sFsqV = LoadShaderModule("fullscreen.vert.spv");
    VkShaderModule sDdnF = LoadShaderModule("depth_downsample.frag.spv");
    VkShaderModule sCldF = LoadShaderModule("clouds.frag.spv");
    VkShaderModule sClcF = LoadShaderModule("cloud_composite.frag.spv");
    VkShaderModule sTrnV = LoadShaderModule("transparent.vert.spv"), sTrnF = LoadShaderModule("transparent.frag.spv");
    VkShaderModule sBrgF = LoadShaderModule("post_bright.frag.spv"), sBlrF = LoadShaderModule("post_blur.frag.spv");
    VkShaderModule sCmpF = LoadShaderModule("post_compose.frag.spv");
    VkShaderModule sHudV = LoadShaderModule("hud.vert.spv"), sHudF = LoadShaderModule("hud.frag.spv");

    if (!sSkyV || !sSkyF || !sShdV || !sShdF || !sPbrV || !sPbrF || !sTerV || !sTerF ||
        !sOcnV || !sOcnF || !sFsqV || !sDdnF || !sCldF || !sClcF || !sTrnV || !sTrnF ||
        !sBrgF || !sBlrF || !sCmpF || !sHudV || !sHudF) {
        return false;
    }

    // Standard 3D Vertex input
    VkVertexInputBindingDescription vBind3D{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription vAttr3D[5] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(Vertex, pos)},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(Vertex, normal)},
        {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, tangent)},
        {3, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(Vertex, uv)},
        {4, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, color)}
    };
    VkVertexInputAttributeDescription vAttrNoTan[4] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(Vertex, pos)},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(Vertex, normal)},
        {3, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(Vertex, uv)},
        {4, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, color)}
    };
    VkVertexInputAttributeDescription vAttrPosOnly[1] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, pos)}
    };
    VkVertexInputBindingDescription vBindHud{0, sizeof(HudVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription vAttrHud[3] = {
        {0, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(HudVertex, posPx)},
        {1, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(HudVertex, uv)},
        {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(HudVertex, color)}
    };

    enum class BlendKind { None, Alpha, Additive, CloudPremult };
    auto BuildPipe = [&](VkShaderModule vs, VkShaderModule fs, VkPipelineLayout layout, VkRenderPass rp,
                         int vMode, VkCullModeFlags cull, bool depthTest, bool depthWrite,
                         VkCompareOp depthOp, bool depthBias, BlendKind blend, bool colorAtt,
                         VkPipeline& out) -> bool {
        VkPipelineShaderStageCreateInfo stages[2] = {};
        stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", nullptr};
        stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", nullptr};

        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        if (vMode == 1) { // Full 3D vertex
            vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &vBind3D;
            vi.vertexAttributeDescriptionCount = 5; vi.pVertexAttributeDescriptions = vAttr3D;
        } else if (vMode == 2) { // Pos-only (shadow / ocean)
            vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &vBind3D;
            vi.vertexAttributeDescriptionCount = 1; vi.pVertexAttributeDescriptions = vAttrPosOnly;
        } else if (vMode == 3) { // HUD 2D vertex
            vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &vBindHud;
            vi.vertexAttributeDescriptionCount = 3; vi.pVertexAttributeDescriptions = vAttrHud;
        } else if (vMode == 4) { // 3D without tangent (terrain / transparent)
            vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &vBind3D;
            vi.vertexAttributeDescriptionCount = 4; vi.pVertexAttributeDescriptions = vAttrNoTan;
        }

        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = 1; vp.scissorCount = 1;

        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = cull;
        rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rs.lineWidth = 1.0f;
        rs.depthBiasEnable = depthBias ? VK_TRUE : VK_FALSE;
        rs.depthBiasConstantFactor = depthBias ? 1.5f : 0.0f;
        rs.depthBiasSlopeFactor = depthBias ? 2.2f : 0.0f;

        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = depthTest ? VK_TRUE : VK_FALSE;
        ds.depthWriteEnable = depthWrite ? VK_TRUE : VK_FALSE;
        ds.depthCompareOp = depthOp;

        VkPipelineColorBlendAttachmentState cba{};
        cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        if (blend == BlendKind::Alpha) {
            cba.blendEnable = VK_TRUE;
            cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            cba.colorBlendOp = VK_BLEND_OP_ADD;
            cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            cba.alphaBlendOp = VK_BLEND_OP_ADD;
        } else if (blend == BlendKind::Additive) {
            cba.blendEnable = VK_TRUE;
            cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
            cba.colorBlendOp = VK_BLEND_OP_ADD;
            cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
            cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            cba.alphaBlendOp = VK_BLEND_OP_ADD;
        } else if (blend == BlendKind::CloudPremult) {
            // out.rgb (in-scattered radiance) + dst.rgb * out.a (transmittance T!)
            cba.blendEnable = VK_TRUE;
            cba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
            cba.dstColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            cba.colorBlendOp = VK_BLEND_OP_ADD;
            cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
            cba.alphaBlendOp = VK_BLEND_OP_ADD;
        }
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = colorAtt ? 1u : 0u;
        cb.pAttachments = colorAtt ? &cba : nullptr;

        VkDynamicState dynStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, 2, dynStates};

        VkGraphicsPipelineCreateInfo pci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        pci.stageCount = 2; pci.pStages = stages;
        pci.pVertexInputState = &vi; pci.pInputAssemblyState = &ia;
        pci.pViewportState = &vp; pci.pRasterizationState = &rs;
        pci.pMultisampleState = &ms; pci.pDepthStencilState = &ds;
        pci.pColorBlendState = &cb; pci.pDynamicState = &dyn;
        pci.layout = layout; pci.renderPass = rp; pci.subpass = 0;

        return vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &pci, nullptr, &out) == VK_SUCCESS;
    };

    bool ok = true;
    ok &= BuildPipe(sShdV, sShdF, m_shadowPipeLayout, m_shadowPass, 2, VK_CULL_MODE_BACK_BIT, true, true, VK_COMPARE_OP_LESS_OR_EQUAL, true, BlendKind::None, false, m_shadowPipe);
    ok &= BuildPipe(sSkyV, sSkyF, m_skyPipeLayout, m_hdrOpaquePass, 0, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, BlendKind::None, true, m_skyPipe);
    ok &= BuildPipe(sSkyV, sSkyF, m_skyPipeLayout, m_cubemapPass,   0, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, BlendKind::None, true, m_skyCubePipe);
    ok &= BuildPipe(sPbrV, sPbrF, m_meshPipeLayout, m_hdrOpaquePass, 1, VK_CULL_MODE_BACK_BIT, true, true, VK_COMPARE_OP_GREATER_OR_EQUAL, false, BlendKind::None, true, m_pbrPipe);
    ok &= BuildPipe(sPbrV, sPbrF, m_meshPipeLayout, m_cubemapPass,   1, VK_CULL_MODE_BACK_BIT, true, true, VK_COMPARE_OP_GREATER_OR_EQUAL, false, BlendKind::None, true, m_pbrCubePipe);
    ok &= BuildPipe(sTerV, sTerF, m_meshPipeLayout, m_hdrOpaquePass, 4, VK_CULL_MODE_BACK_BIT, true, true, VK_COMPARE_OP_GREATER_OR_EQUAL, false, BlendKind::None, true, m_terrainPipe);
    ok &= BuildPipe(sTerV, sTerF, m_meshPipeLayout, m_cubemapPass,   4, VK_CULL_MODE_BACK_BIT, true, true, VK_COMPARE_OP_GREATER_OR_EQUAL, false, BlendKind::None, true, m_terrainCubePipe);
    ok &= BuildPipe(sOcnV, sOcnF, m_meshPipeLayout, m_hdrOpaquePass, 2, VK_CULL_MODE_NONE, true, true, VK_COMPARE_OP_GREATER_OR_EQUAL, false, BlendKind::None, true, m_oceanPipe);
    ok &= BuildPipe(sOcnV, sOcnF, m_meshPipeLayout, m_cubemapPass,   2, VK_CULL_MODE_NONE, true, true, VK_COMPARE_OP_GREATER_OR_EQUAL, false, BlendKind::None, true, m_oceanCubePipe);

    ok &= BuildPipe(sFsqV, sDdnF, m_singlePostLayout, m_depthDownPass, 0, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, BlendKind::None, true, m_depthDownPipe);
    ok &= BuildPipe(sFsqV, sCldF, m_cloudPipeLayout,  m_cloudPass,     0, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, BlendKind::None, true, m_cloudPipe);
    ok &= BuildPipe(sFsqV, sClcF, m_cloudPipeLayout,  m_hdrTransPass,  0, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, BlendKind::CloudPremult, true, m_cloudCompPipe);
    ok &= BuildPipe(sTrnV, sTrnF, m_transPipeLayout,  m_hdrTransPass,  4, VK_CULL_MODE_NONE, true, false, VK_COMPARE_OP_GREATER_OR_EQUAL, false, BlendKind::Alpha, true, m_transPipe);
    ok &= BuildPipe(sTrnV, sTrnF, m_transPipeLayout,  m_hdrTransPass,  4, VK_CULL_MODE_NONE, true, false, VK_COMPARE_OP_GREATER_OR_EQUAL, false, BlendKind::Additive, true, m_transAddPipe);

    ok &= BuildPipe(sFsqV, sBrgF, m_singlePostLayout,  m_bloomPass, 0, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, BlendKind::None, true, m_bloomBrightPipe);
    ok &= BuildPipe(sFsqV, sBlrF, m_singlePostLayout,  m_bloomPass, 0, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, BlendKind::None, true, m_bloomBlurPipe);
    ok &= BuildPipe(sFsqV, sCmpF, m_postComposeLayout, m_finalPass, 0, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, BlendKind::None, true, m_postComposePipe);
    ok &= BuildPipe(sHudV, sHudF, m_hudPipeLayout,     m_finalPass, 3, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, BlendKind::Alpha, true, m_hudPipe);

    for (VkShaderModule m : {sSkyV, sSkyF, sShdV, sShdF, sPbrV, sPbrF, sTerV, sTerF, sOcnV, sOcnF,
                             sFsqV, sDdnF, sCldF, sClcF, sTrnV, sTrnF, sBrgF, sBlrF, sCmpF, sHudV, sHudF}) {
        vkDestroyShaderModule(m_device, m, nullptr);
    }
    if (!ok) {
        m_lastError = "Failed to create one or more Vulkan graphics pipelines.";
    }
    return ok;
}

bool VulkanRenderer::UploadMesh(const MeshData& mesh, GpuMesh& out) {
    out.boundsMin = mesh.boundsMin;
    out.boundsMax = mesh.boundsMax;
    out.vertexCount = static_cast<uint32_t>(mesh.vertices.size());
    out.indexCount = static_cast<uint32_t>(mesh.indices.size());
    if (out.vertexCount == 0 || out.indexCount == 0) return true;

    VkDeviceSize vbSize = sizeof(Vertex) * mesh.vertices.size();
    VkDeviceSize ibSize = sizeof(uint32_t) * mesh.indices.size();

    GpuBuffer stgVB, stgIB;
    if (!CreateBuffer(vbSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, stgVB, true)) return false;
    if (!CreateBuffer(ibSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, stgIB, true)) return false;
    std::memcpy(stgVB.mapped, mesh.vertices.data(), static_cast<size_t>(vbSize));
    std::memcpy(stgIB.mapped, mesh.indices.data(), static_cast<size_t>(ibSize));

    if (!CreateBuffer(vbSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, out.vb)) return false;
    if (!CreateBuffer(ibSize, VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, out.ib)) return false;

    VkCommandBuffer cmd = BeginSingleTimeCommands();
    VkBufferCopy c1{0, 0, vbSize}, c2{0, 0, ibSize};
    vkCmdCopyBuffer(cmd, stgVB.buffer, out.vb.buffer, 1, &c1);
    vkCmdCopyBuffer(cmd, stgIB.buffer, out.ib.buffer, 1, &c2);
    EndSingleTimeCommands(cmd);

    DestroyBuffer(stgVB);
    DestroyBuffer(stgIB);
    return true;
}

bool VulkanRenderer::UploadTexture2D(const Texture2DData& tex, bool generateMips, GpuImage& out) {
    uint32_t w = static_cast<uint32_t>(tex.width);
    uint32_t h = static_cast<uint32_t>(tex.height);
    uint32_t mips = generateMips ? (static_cast<uint32_t>(std::floor(std::log2(std::max(w, h)))) + 1u) : 1u;
    VkFormat fmt = tex.srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;

    if (!CreateImage(w, h, 1, mips, 1, fmt, VK_IMAGE_TILING_OPTIMAL,
                     VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                     0, VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_COLOR_BIT, out)) return false;

    GpuBuffer stg;
    VkDeviceSize sz = static_cast<VkDeviceSize>(tex.rgba.size());
    if (!CreateBuffer(sz, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, stg, true)) return false;
    std::memcpy(stg.mapped, tex.rgba.data(), static_cast<size_t>(sz));

    VkCommandBuffer cmd = BeginSingleTimeCommands();
    TransitionImageLayout(cmd, out.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, mips, 0, 1);

    VkBufferImageCopy reg{};
    reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    reg.imageExtent = {w, h, 1};
    vkCmdCopyBufferToImage(cmd, stg.buffer, out.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);

    int32_t mipW = static_cast<int32_t>(w);
    int32_t mipH = static_cast<int32_t>(h);
    for (uint32_t i = 1; i < mips; ++i) {
        TransitionImageLayout(cmd, out.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, i - 1, 1, 0, 1);
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 0, 1};
        blit.srcOffsets[1] = {mipW, mipH, 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1};
        blit.dstOffsets[1] = {std::max(1, mipW / 2), std::max(1, mipH / 2), 1};
        vkCmdBlitImage(cmd, out.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, out.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
        TransitionImageLayout(cmd, out.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, i - 1, 1, 0, 1);
        mipW = std::max(1, mipW / 2);
        mipH = std::max(1, mipH / 2);
    }
    TransitionImageLayout(cmd, out.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, mips - 1, 1, 0, 1);
    EndSingleTimeCommands(cmd);

    DestroyBuffer(stg);
    return true;
}

bool VulkanRenderer::UploadTexture3D(const Texture3DData& vol, GpuImage& out) {
    uint32_t w = static_cast<uint32_t>(vol.width), h = static_cast<uint32_t>(vol.height), d = static_cast<uint32_t>(vol.depth);
    if (!CreateImage(w, h, d, 1, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_TILING_OPTIMAL,
                     VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, 0,
                     VK_IMAGE_VIEW_TYPE_3D, VK_IMAGE_ASPECT_COLOR_BIT, out)) return false;

    GpuBuffer stg;
    VkDeviceSize sz = static_cast<VkDeviceSize>(vol.rgba.size());
    if (!CreateBuffer(sz, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, stg, true)) return false;
    std::memcpy(stg.mapped, vol.rgba.data(), static_cast<size_t>(sz));

    VkCommandBuffer cmd = BeginSingleTimeCommands();
    TransitionImageLayout(cmd, out.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy reg{};
    reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    reg.imageExtent = {w, h, d};
    vkCmdCopyBufferToImage(cmd, stg.buffer, out.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
    TransitionImageLayout(cmd, out.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    EndSingleTimeCommands(cmd);

    DestroyBuffer(stg);
    return true;
}

bool VulkanRenderer::UploadMaterial(const MaterialTextureSet& set, GpuMaterial& out) {
    if (!UploadTexture2D(set.albedo, true, out.albedo)) return false;
    if (!UploadTexture2D(set.normal, true, out.normal)) return false;
    if (!UploadTexture2D(set.orm,    true, out.orm))    return false;

    VkDescriptorImageInfo infos[3] = {
        {m_samplerLinearRepeat, out.albedo.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {m_samplerLinearRepeat, out.normal.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {m_samplerLinearRepeat, out.orm.view,    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}
    };
    VkWriteDescriptorSet writes[3] = {};
    for (uint32_t i = 0; i < 3; ++i) {
        writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, out.descSet, i, 0, 1,
                     VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &infos[i], nullptr, nullptr};
    }
    vkUpdateDescriptorSets(m_device, 3, writes, 0, nullptr);
    return true;
}

void VulkanRenderer::OnResize(int width, int height) {
    m_pendingWidth = width;
    m_pendingHeight = height;
    m_needResize = true;
}

void VulkanRenderer::SetQuality(const RenderQualitySettings& quality) {
    uint32_t newShdRes = (quality.shadowQuality >= 2) ? 2048u : (quality.shadowQuality == 1 ? 1024u : 512u);
    if (newShdRes != m_shadowRes) {
        m_shadowRes = newShdRes;
        m_needShadowRecreate = true;
    }
    if (quality.reflectionQuality != m_quality.reflectionQuality) {
        m_needFullCubemapRefresh = true;
    }
    m_quality = quality;
}

void VulkanRenderer::NotifySceneReset() {
    m_needFullCubemapRefresh = true;
    m_historyResetPending = true;
    m_adaptedExposure = 1.02f;
}

bool VulkanRenderer::RecreateSwapchain(int reqW, int reqH) {
    if (reqW <= 0 || reqH <= 0) return false;
    vkDeviceWaitIdle(m_device);
    DestroySwapchainAndScreenTargets();
    if (!CreateSwapchain(reqW, reqH)) return false;
    if (!CreateScreenTargets()) return false;
    UpdateScreenDescriptorSets();
    m_historyResetPending = true;
    m_needResize = false;
    return true;
}

} // namespace bw
