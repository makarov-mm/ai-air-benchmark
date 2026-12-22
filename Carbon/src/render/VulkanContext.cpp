#include "render/VulkanContext.h"
#include <fstream>
#include <cstdio>
#include <cstring>
#include <algorithm>

namespace bw {

const char* VkResultToEnglishString(VkResult res) {
    switch (res) {
        case VK_SUCCESS: return "VK_SUCCESS (0): Operation completed successfully";
        case VK_NOT_READY: return "VK_NOT_READY (1): Fence or query has not yet completed";
        case VK_TIMEOUT: return "VK_TIMEOUT (2): Wait operation timed out";
        case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR (1000001003): Swapchain no longer matches surface properties exactly";
        case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY (-1): Host memory allocation failed";
        case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY (-2): Device GPU memory allocation failed";
        case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED (-3): Vulkan initialization failed";
        case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST (-4): Logical or physical GPU device was lost";
        case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT (-6): Requested Vulkan layer is not installed";
        case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT (-7): Requested Vulkan extension is not supported";
        case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT (-8): Requested GPU feature is not supported";
        case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER (-9): Installed GPU driver does not support Vulkan 1.3";
        case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR (-1000000000): Window surface is no longer available";
        case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR (-1000001004): Swapchain is out of date for window dimensions";
        default: return "Vulkan API returned an unexpected status code";
    }
}

static std::string FormatVkError(const char* step, VkResult res) {
    char buf[256];
    std::snprintf(buf, sizeof(buf), "%s failed with code %d: %s",
                  step, static_cast<int>(res), VkResultToEnglishString(res));
    return std::string(buf);
}

VKAPI_ATTR VkBool32 VKAPI_CALL VulkanContext::DebugCallback(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT type,
    const VkDebugUtilsMessengerCallbackDataEXT* callbackData,
    void* userData) {
    (void)type;
    auto* self = static_cast<VulkanContext*>(userData);
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
        if (self) self->m_validationErrorCount++;
        if (callbackData && callbackData->pMessage) {
            OutputDebugStringA("[VULKAN VALIDATION ERROR] ");
            OutputDebugStringA(callbackData->pMessage);
            OutputDebugStringA("\n");
            std::fprintf(stderr, "[VULKAN VALIDATION ERROR] %s\n", callbackData->pMessage);
        }
    } else if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        if (callbackData && callbackData->pMessage) {
            OutputDebugStringA("[VULKAN VALIDATION WARNING] ");
            OutputDebugStringA(callbackData->pMessage);
            OutputDebugStringA("\n");
        }
    }
    return VK_FALSE;
}

VulkanContext::~VulkanContext() {
    Shutdown();
}

const char* VulkanContext::GetPresentModeName() const {
    switch (m_presentMode) {
        case VK_PRESENT_MODE_IMMEDIATE_KHR: return "IMMEDIATE (Uncapped)";
        case VK_PRESENT_MODE_MAILBOX_KHR:   return "MAILBOX (Triple-Buffered Fast)";
        case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO_RELAXED";
        case VK_PRESENT_MODE_FIFO_KHR:      return "FIFO (V-Sync)";
        default:                            return "UNKNOWN";
    }
}

bool VulkanContext::Initialize(HWND hwnd, uint32_t clientWidth, uint32_t clientHeight, bool preferUncappedPresent, std::string& outError) {
    m_preferUncappedPresent = preferUncappedPresent;

    // 1. Check optional validation layer in Debug builds
    bool wantValidation = false;
#ifdef _DEBUG
    wantValidation = true;
#endif
    uint32_t layerCount = 0;
    vkEnumerateInstanceLayerProperties(&layerCount, nullptr);
    std::vector<VkLayerProperties> availLayers(layerCount);
    if (layerCount > 0) {
        vkEnumerateInstanceLayerProperties(&layerCount, availLayers.data());
    }

    const char* kValidationLayerName = "VK_LAYER_KHRONOS_validation";
    bool hasValidationLayer = false;
    for (const auto& lp : availLayers) {
        if (std::strcmp(lp.layerName, kValidationLayerName) == 0) {
            hasValidationLayer = true;
            break;
        }
    }

    uint32_t extCount = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &extCount, nullptr);
    std::vector<VkExtensionProperties> availExts(extCount);
    if (extCount > 0) {
        vkEnumerateInstanceExtensionProperties(nullptr, &extCount, availExts.data());
    }
    bool hasDebugUtils = false;
    for (const auto& ep : availExts) {
        if (std::strcmp(ep.extensionName, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0) {
            hasDebugUtils = true;
            break;
        }
    }

    std::vector<const char*> enabledLayers;
    std::vector<const char*> enabledExts = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_KHR_WIN32_SURFACE_EXTENSION_NAME
    };

    if (wantValidation && hasValidationLayer) {
        enabledLayers.push_back(kValidationLayerName);
        m_validationEnabled = true;
        if (hasDebugUtils) {
            enabledExts.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        }
    }

    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "BREAKWATER";
    appInfo.applicationVersion = VK_MAKE_API_VERSION(0, 1, 0, 0);
    appInfo.pEngineName = "BreakwaterCustomVulkan";
    appInfo.engineVersion = VK_MAKE_API_VERSION(0, 1, 0, 0);
    appInfo.apiVersion = VK_API_VERSION_1_3;

    VkInstanceCreateInfo instInfo{};
    instInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    instInfo.pApplicationInfo = &appInfo;
    instInfo.enabledLayerCount = static_cast<uint32_t>(enabledLayers.size());
    instInfo.ppEnabledLayerNames = enabledLayers.empty() ? nullptr : enabledLayers.data();
    instInfo.enabledExtensionCount = static_cast<uint32_t>(enabledExts.size());
    instInfo.ppEnabledExtensionNames = enabledExts.data();

    VkResult res = vkCreateInstance(&instInfo, nullptr, &m_instance);
    if (res != VK_SUCCESS) {
        outError = FormatVkError("vkCreateInstance", res);
        return false;
    }

    if (m_validationEnabled && hasDebugUtils) {
        auto pfnCreateMessenger = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(m_instance, "vkCreateDebugUtilsMessengerEXT"));
        if (pfnCreateMessenger) {
            VkDebugUtilsMessengerCreateInfoEXT dbgInfo{};
            dbgInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
            dbgInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                      VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
            dbgInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                                  VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                  VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
            dbgInfo.pfnUserCallback = DebugCallback;
            dbgInfo.pUserData = this;
            pfnCreateMessenger(m_instance, &dbgInfo, nullptr, &m_debugMessenger);
        }
    }

    // 2. Create Win32 Surface
    VkWin32SurfaceCreateInfoKHR surfInfo{};
    surfInfo.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
    surfInfo.hinstance = GetModuleHandleW(nullptr);
    surfInfo.hwnd = hwnd;
    res = vkCreateWin32SurfaceKHR(m_instance, &surfInfo, nullptr, &m_surface);
    if (res != VK_SUCCESS) {
        outError = FormatVkError("vkCreateWin32SurfaceKHR", res);
        return false;
    }

    // 3. Pick Physical Device (strongly prefer Discrete GPU -> RTX 4060!)
    uint32_t gpuCount = 0;
    vkEnumeratePhysicalDevices(m_instance, &gpuCount, nullptr);
    if (gpuCount == 0) {
        outError = "No Vulkan-capable GPU was detected on this system.";
        return false;
    }
    std::vector<VkPhysicalDevice> gpus(gpuCount);
    vkEnumeratePhysicalDevices(m_instance, &gpuCount, gpus.data());

    int bestScore = -1;
    for (VkPhysicalDevice candidate : gpus) {
        VkPhysicalDeviceProperties props{};
        VkPhysicalDeviceFeatures feats{};
        vkGetPhysicalDeviceProperties(candidate, &props);
        vkGetPhysicalDeviceFeatures(candidate, &feats);
        if (props.apiVersion < VK_API_VERSION_1_3) continue;

        // Check queue families
        uint32_t qCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &qCount, nullptr);
        std::vector<VkQueueFamilyProperties> qProps(qCount);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &qCount, qProps.data());

        int gfxQ = -1;
        int presQ = -1;
        for (uint32_t qi = 0; qi < qCount; ++qi) {
            if (qProps[qi].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
                if (gfxQ < 0) gfxQ = static_cast<int>(qi);
            }
            VkBool32 supPres = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(candidate, qi, m_surface, &supPres);
            if (supPres) {
                if (presQ < 0 || qi == static_cast<uint32_t>(gfxQ)) presQ = static_cast<int>(qi);
            }
        }
        if (gfxQ < 0 || presQ < 0) continue;

        // Check swapchain extension
        uint32_t dExtCount = 0;
        vkEnumerateDeviceExtensionProperties(candidate, nullptr, &dExtCount, nullptr);
        std::vector<VkExtensionProperties> dExts(dExtCount);
        vkEnumerateDeviceExtensionProperties(candidate, nullptr, &dExtCount, dExts.data());
        bool hasSwapchain = false;
        for (const auto& de : dExts) {
            if (std::strcmp(de.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) {
                hasSwapchain = true;
                break;
            }
        }
        if (!hasSwapchain) continue;

        int score = 100;
        if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) score += 10000;
        else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) score += 1000;
        if (feats.samplerAnisotropy) score += 200;

        if (score > bestScore) {
            bestScore = score;
            m_physicalDevice = candidate;
            m_gpuProps = props;
            m_graphicsQueueFamily = static_cast<uint32_t>(gfxQ);
            m_presentQueueFamily = static_cast<uint32_t>(presQ);
        }
    }

    if (m_physicalDevice == VK_NULL_HANDLE) {
        outError = "No Vulkan 1.3 physical device supporting Win32 presentation was found.";
        return false;
    }

    vkGetPhysicalDeviceMemoryProperties(m_physicalDevice, &m_memProps);
    m_gpuName = m_gpuProps.deviceName;
    m_supportsTimestamps = (m_gpuProps.limits.timestampComputeAndGraphics == VK_TRUE);
    m_timestampPeriodNs = m_gpuProps.limits.timestampPeriod;

    // 4. Create Logical Device & Queues
    std::vector<VkDeviceQueueCreateInfo> queueInfos;
    float queuePriority = 1.0f;
    VkDeviceQueueCreateInfo gfxQInfo{};
    gfxQInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    gfxQInfo.queueFamilyIndex = m_graphicsQueueFamily;
    gfxQInfo.queueCount = 1;
    gfxQInfo.pQueuePriorities = &queuePriority;
    queueInfos.push_back(gfxQInfo);

    if (m_presentQueueFamily != m_graphicsQueueFamily) {
        VkDeviceQueueCreateInfo presQInfo = gfxQInfo;
        presQInfo.queueFamilyIndex = m_presentQueueFamily;
        queueInfos.push_back(presQInfo);
    }

    VkPhysicalDeviceFeatures supportedFeats{};
    vkGetPhysicalDeviceFeatures(m_physicalDevice, &supportedFeats);
    VkPhysicalDeviceFeatures enabledFeats{};
    enabledFeats.samplerAnisotropy = supportedFeats.samplerAnisotropy;
    enabledFeats.depthClamp = supportedFeats.depthClamp;

    const char* deviceExts[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    VkDeviceCreateInfo devInfo{};
    devInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    devInfo.queueCreateInfoCount = static_cast<uint32_t>(queueInfos.size());
    devInfo.pQueueCreateInfos = queueInfos.data();
    devInfo.pEnabledFeatures = &enabledFeats;
    devInfo.enabledExtensionCount = 1;
    devInfo.ppEnabledExtensionNames = deviceExts;

    res = vkCreateDevice(m_physicalDevice, &devInfo, nullptr, &m_device);
    if (res != VK_SUCCESS) {
        outError = FormatVkError("vkCreateDevice", res);
        return false;
    }

    vkGetDeviceQueue(m_device, m_graphicsQueueFamily, 0, &m_graphicsQueue);
    vkGetDeviceQueue(m_device, m_presentQueueFamily, 0, &m_presentQueue);

    // 5. Command Pools, Command Buffers, Synchronization & GPU Timestamp Query Pools
    VkCommandPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    poolInfo.queueFamilyIndex = m_graphicsQueueFamily;
    poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    res = vkCreateCommandPool(m_device, &poolInfo, nullptr, &m_uploadCmdPool);
    if (res != VK_SUCCESS) {
        outError = FormatVkError("vkCreateCommandPool(upload)", res);
        return false;
    }

    for (uint32_t i = 0; i < kFramesInFlight; ++i) {
        VkCommandPoolCreateInfo fpInfo{};
        fpInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        fpInfo.queueFamilyIndex = m_graphicsQueueFamily;
        fpInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        vkCreateCommandPool(m_device, &fpInfo, nullptr, &m_frameCmdPools[i]);

        VkCommandBufferAllocateInfo cbAlloc{};
        cbAlloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cbAlloc.commandPool = m_frameCmdPools[i];
        cbAlloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cbAlloc.commandBufferCount = 1;
        vkAllocateCommandBuffers(m_device, &cbAlloc, &m_frameCmdBuffers[i]);

        VkSemaphoreCreateInfo semInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, nullptr, 0};
        vkCreateSemaphore(m_device, &semInfo, nullptr, &m_imageAvailableSemaphores[i]);

        VkFenceCreateInfo fenceInfo{};
        fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        vkCreateFence(m_device, &fenceInfo, nullptr, &m_inFlightFences[i]);

        if (m_supportsTimestamps) {
            VkQueryPoolCreateInfo qpInfo{};
            qpInfo.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
            qpInfo.queryType = VK_QUERY_TYPE_TIMESTAMP;
            qpInfo.queryCount = 2;
            if (vkCreateQueryPool(m_device, &qpInfo, nullptr, &m_timestampPools[i]) != VK_SUCCESS) {
                m_supportsTimestamps = false;
            }
        }
        m_timestampValid[i] = false;
    }

    // 6. Create Swapchain
    if (!CreateSwapchainInternal(clientWidth, clientHeight, outError)) {
        return false;
    }

    return true;
}

bool VulkanContext::CreateSwapchainInternal(uint32_t width, uint32_t height, std::string& outError) {
    VkSurfaceCapabilitiesKHR caps{};
    VkResult res = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_physicalDevice, m_surface, &caps);
    if (res != VK_SUCCESS) {
        outError = FormatVkError("vkGetPhysicalDeviceSurfaceCapabilitiesKHR", res);
        return false;
    }

    if (caps.currentExtent.width == 0 || caps.currentExtent.height == 0) {
        m_swapchainExtent = {0, 0};
        return true; // Window minimized
    }

    uint32_t fmtCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_physicalDevice, m_surface, &fmtCount, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(fmtCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_physicalDevice, m_surface, &fmtCount, formats.data());

    VkSurfaceFormatKHR chosenFormat = formats[0];
    m_swapchainIsSrgb = false;
    for (const auto& f : formats) {
        if ((f.format == VK_FORMAT_B8G8R8A8_SRGB || f.format == VK_FORMAT_R8G8B8A8_SRGB) &&
            f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosenFormat = f;
            m_swapchainIsSrgb = true;
            break;
        }
    }
    if (!m_swapchainIsSrgb) {
        for (const auto& f : formats) {
            if (f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) {
                chosenFormat = f;
                break;
            }
        }
    }
    m_swapchainFormat = chosenFormat.format;

    uint32_t pmCount = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(m_physicalDevice, m_surface, &pmCount, nullptr);
    std::vector<VkPresentModeKHR> presentModes(pmCount);
    vkGetPhysicalDeviceSurfacePresentModesKHR(m_physicalDevice, m_surface, &pmCount, presentModes.data());

    auto supportsMode = [&](VkPresentModeKHR m) {
        return std::find(presentModes.begin(), presentModes.end(), m) != presentModes.end();
    };

    m_presentMode = VK_PRESENT_MODE_FIFO_KHR;
    if (m_preferUncappedPresent) {
        // Benchmark mode: disable frame cap where supported!
        if (supportsMode(VK_PRESENT_MODE_IMMEDIATE_KHR)) {
            m_presentMode = VK_PRESENT_MODE_IMMEDIATE_KHR;
        } else if (supportsMode(VK_PRESENT_MODE_MAILBOX_KHR)) {
            m_presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
        }
    } else {
        // Normal play: smooth low-latency MAILBOX if available, else tear-free FIFO
        if (supportsMode(VK_PRESENT_MODE_MAILBOX_KHR)) {
            m_presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
        }
    }

    VkExtent2D extent = caps.currentExtent;
    if (extent.width == 0xFFFFFFFFu) {
        extent.width = std::clamp(width, caps.minImageExtent.width, caps.maxImageExtent.width);
        extent.height = std::clamp(height, caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    m_swapchainExtent = extent;

    uint32_t imageCount = std::max(caps.minImageCount + 1u, 3u);
    if (caps.maxImageCount > 0 && imageCount > caps.maxImageCount) {
        imageCount = caps.maxImageCount;
    }

    VkSwapchainCreateInfoKHR scInfo{};
    scInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    scInfo.surface = m_surface;
    scInfo.minImageCount = imageCount;
    scInfo.imageFormat = chosenFormat.format;
    scInfo.imageColorSpace = chosenFormat.colorSpace;
    scInfo.imageExtent = extent;
    scInfo.imageArrayLayers = 1;
    scInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT);

    uint32_t qFamilies[2] = {m_graphicsQueueFamily, m_presentQueueFamily};
    if (m_graphicsQueueFamily != m_presentQueueFamily) {
        scInfo.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        scInfo.queueFamilyIndexCount = 2;
        scInfo.pQueueFamilyIndices = qFamilies;
    } else {
        scInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }
    scInfo.preTransform = caps.currentTransform;
    scInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    scInfo.presentMode = m_presentMode;
    scInfo.clipped = VK_TRUE;

    res = vkCreateSwapchainKHR(m_device, &scInfo, nullptr, &m_swapchain);
    if (res != VK_SUCCESS) {
        outError = FormatVkError("vkCreateSwapchainKHR", res);
        return false;
    }

    uint32_t actualImgCount = 0;
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &actualImgCount, nullptr);
    m_swapchainImages.resize(actualImgCount);
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &actualImgCount, m_swapchainImages.data());

    m_swapchainImageViews.resize(actualImgCount);
    m_renderFinishedSemaphores.resize(actualImgCount, VK_NULL_HANDLE);
    for (size_t i = 0; i < actualImgCount; ++i) {
        VkImageViewCreateInfo ivInfo{};
        ivInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        ivInfo.image = m_swapchainImages[i];
        ivInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        ivInfo.format = m_swapchainFormat;
        ivInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        ivInfo.subresourceRange.baseMipLevel = 0;
        ivInfo.subresourceRange.levelCount = 1;
        ivInfo.subresourceRange.baseArrayLayer = 0;
        ivInfo.subresourceRange.layerCount = 1;
        vkCreateImageView(m_device, &ivInfo, nullptr, &m_swapchainImageViews[i]);

        VkSemaphoreCreateInfo semInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, nullptr, 0};
        vkCreateSemaphore(m_device, &semInfo, nullptr, &m_renderFinishedSemaphores[i]);
    }

    return true;
}

void VulkanContext::CleanupSwapchain() {
    if (m_device == VK_NULL_HANDLE) return;
    for (VkSemaphore sem : m_renderFinishedSemaphores) {
        if (sem != VK_NULL_HANDLE) vkDestroySemaphore(m_device, sem, nullptr);
    }
    m_renderFinishedSemaphores.clear();
    for (VkImageView iv : m_swapchainImageViews) {
        if (iv != VK_NULL_HANDLE) vkDestroyImageView(m_device, iv, nullptr);
    }
    m_swapchainImageViews.clear();
    m_swapchainImages.clear();
    if (m_swapchain != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(m_device, m_swapchain, nullptr);
        m_swapchain = VK_NULL_HANDLE;
    }
}

bool VulkanContext::RecreateSwapchain(uint32_t clientWidth, uint32_t clientHeight, std::string& outError) {
    if (clientWidth == 0 || clientHeight == 0) {
        m_swapchainExtent = {0, 0};
        return true;
    }
    // Wait on in-flight fences only during explicit window resize event (never in normal frame loop!)
    vkWaitForFences(m_device, kFramesInFlight, m_inFlightFences.data(), VK_TRUE, UINT64_MAX);
    vkQueueWaitIdle(m_presentQueue);
    CleanupSwapchain();
    return CreateSwapchainInternal(clientWidth, clientHeight, outError);
}

bool VulkanContext::BeginFrame(uint32_t& outImageIndex, VkCommandBuffer& outCmd, float& outLastGpuFrameMs) {
    if (m_swapchain == VK_NULL_HANDLE || m_swapchainExtent.width == 0 || m_swapchainExtent.height == 0) {
        return false;
    }

    vkWaitForFences(m_device, 1, &m_inFlightFences[m_currentFrame], VK_TRUE, UINT64_MAX);

    // Read completed GPU timestamp from this frame slot's previous iteration (zero pipeline stall!)
    if (m_supportsTimestamps && m_timestampValid[m_currentFrame]) {
        uint64_t timestamps[2] = {};
        VkResult qr = vkGetQueryPoolResults(
            m_device, m_timestampPools[m_currentFrame], 0, 2,
            sizeof(timestamps), timestamps, sizeof(uint64_t),
            VK_QUERY_RESULT_64_BIT);
        if (qr == VK_SUCCESS && timestamps[1] > timestamps[0]) {
            double deltaNs = static_cast<double>(timestamps[1] - timestamps[0]) * static_cast<double>(m_timestampPeriodNs);
            outLastGpuFrameMs = static_cast<float>(deltaNs / 1000000.0);
        }
    }

    VkResult res = vkAcquireNextImageKHR(
        m_device, m_swapchain, UINT64_MAX,
        m_imageAvailableSemaphores[m_currentFrame], VK_NULL_HANDLE,
        &outImageIndex);

    if (res == VK_ERROR_OUT_OF_DATE_KHR) {
        return false;
    }
    if (res != VK_SUCCESS && res != VK_SUBOPTIMAL_KHR) {
        return false;
    }

    vkResetFences(m_device, 1, &m_inFlightFences[m_currentFrame]);
    vkResetCommandPool(m_device, m_frameCmdPools[m_currentFrame], 0);

    outCmd = m_frameCmdBuffers[m_currentFrame];
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(outCmd, &beginInfo);

    if (m_supportsTimestamps) {
        vkCmdResetQueryPool(outCmd, m_timestampPools[m_currentFrame], 0, 2);
        vkCmdWriteTimestamp(outCmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, m_timestampPools[m_currentFrame], 0);
        m_timestampValid[m_currentFrame] = true;
    }

    return true;
}

bool VulkanContext::EndFrameAndPresent(uint32_t imageIndex, VkCommandBuffer cmd, bool& outNeedsRecreate) {
    outNeedsRecreate = false;
    if (m_supportsTimestamps) {
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, m_timestampPools[m_currentFrame], 1);
    }
    vkEndCommandBuffer(cmd);

    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSemaphore renderDoneSem = m_renderFinishedSemaphores[imageIndex];

    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &m_imageAvailableSemaphores[m_currentFrame];
    submit.pWaitDstStageMask = &waitStage;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &renderDoneSem;

    VkResult res = vkQueueSubmit(m_graphicsQueue, 1, &submit, m_inFlightFences[m_currentFrame]);
    if (res != VK_SUCCESS) {
        return false;
    }

    VkPresentInfoKHR present{};
    present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &renderDoneSem;
    present.swapchainCount = 1;
    present.pSwapchains = &m_swapchain;
    present.pImageIndices = &imageIndex;

    res = vkQueuePresentKHR(m_presentQueue, &present);
    if (res == VK_ERROR_OUT_OF_DATE_KHR || res == VK_SUBOPTIMAL_KHR) {
        outNeedsRecreate = true;
    }

    m_currentFrame = (m_currentFrame + 1) % kFramesInFlight;
    return true;
}

uint32_t VulkanContext::FindMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags properties) const {
    for (uint32_t i = 0; i < m_memProps.memoryTypeCount; ++i) {
        if ((typeFilter & (1u << i)) &&
            (m_memProps.memoryTypes[i].propertyFlags & properties) == properties) {
            return i;
        }
    }
    return UINT32_MAX;
}

bool VulkanContext::CreateBuffer(
    VkDeviceSize size,
    VkBufferUsageFlags usage,
    VkMemoryPropertyFlags properties,
    GpuBuffer& outBuf,
    bool mapPersistent) {
    DestroyBuffer(outBuf);
    VkBufferCreateInfo bInfo{};
    bInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bInfo.size = size;
    bInfo.usage = usage;
    bInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(m_device, &bInfo, nullptr, &outBuf.buffer) != VK_SUCCESS) return false;

    VkMemoryRequirements memReq{};
    vkGetBufferMemoryRequirements(m_device, outBuf.buffer, &memReq);
    uint32_t memType = FindMemoryType(memReq.memoryTypeBits, properties);
    if (memType == UINT32_MAX) return false;

    VkMemoryAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc.allocationSize = memReq.size;
    alloc.memoryTypeIndex = memType;
    if (vkAllocateMemory(m_device, &alloc, nullptr, &outBuf.memory) != VK_SUCCESS) return false;

    vkBindBufferMemory(m_device, outBuf.buffer, outBuf.memory, 0);
    outBuf.size = size;
    if (mapPersistent) {
        vkMapMemory(m_device, outBuf.memory, 0, size, 0, &outBuf.mapped);
    }
    return true;
}

void VulkanContext::DestroyBuffer(GpuBuffer& buf) {
    if (m_device == VK_NULL_HANDLE) return;
    if (buf.mapped) {
        vkUnmapMemory(m_device, buf.memory);
        buf.mapped = nullptr;
    }
    if (buf.buffer != VK_NULL_HANDLE) {
        vkDestroyBuffer(m_device, buf.buffer, nullptr);
        buf.buffer = VK_NULL_HANDLE;
    }
    if (buf.memory != VK_NULL_HANDLE) {
        vkFreeMemory(m_device, buf.memory, nullptr);
        buf.memory = VK_NULL_HANDLE;
    }
    buf.size = 0;
}

VkCommandBuffer VulkanContext::BeginOneTimeCommands() {
    VkCommandBufferAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    alloc.commandPool = m_uploadCmdPool;
    alloc.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(m_device, &alloc, &cmd);

    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &begin);
    return cmd;
}

void VulkanContext::EndOneTimeCommands(VkCommandBuffer cmd) {
    vkEndCommandBuffer(cmd);
    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;

    VkFence tempFence = VK_NULL_HANDLE;
    VkFenceCreateInfo fInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0};
    vkCreateFence(m_device, &fInfo, nullptr, &tempFence);
    vkQueueSubmit(m_graphicsQueue, 1, &submit, tempFence);
    vkWaitForFences(m_device, 1, &tempFence, VK_TRUE, UINT64_MAX);
    vkDestroyFence(m_device, tempFence, nullptr);
    vkFreeCommandBuffers(m_device, m_uploadCmdPool, 1, &cmd);
}

bool VulkanContext::UploadStaticBuffer(const void* data, VkDeviceSize size, VkBufferUsageFlags usage, GpuBuffer& outBuf) {
    if (size == 0 || !data) return false;
    GpuBuffer staging{};
    if (!CreateBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      staging, true)) {
        return false;
    }
    std::memcpy(staging.mapped, data, static_cast<size_t>(size));

    if (!CreateBuffer(size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, outBuf, false)) {
        DestroyBuffer(staging);
        return false;
    }

    VkCommandBuffer cmd = BeginOneTimeCommands();
    VkBufferCopy copyRegion{0, 0, size};
    vkCmdCopyBuffer(cmd, staging.buffer, outBuf.buffer, 1, &copyRegion);
    EndOneTimeCommands(cmd);

    DestroyBuffer(staging);
    return true;
}

bool VulkanContext::CreateImage(
    uint32_t width,
    uint32_t height,
    uint32_t mipLevels,
    uint32_t arrayLayers,
    VkImageCreateFlags flags,
    VkFormat format,
    VkImageUsageFlags usage,
    VkImageAspectFlags viewAspect,
    VkImageViewType viewType,
    GpuImage& outImg) {
    DestroyImage(outImg);
    VkImageCreateInfo imgInfo{};
    imgInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imgInfo.flags = flags;
    imgInfo.imageType = VK_IMAGE_TYPE_2D;
    imgInfo.extent = {width, height, 1};
    imgInfo.mipLevels = mipLevels;
    imgInfo.arrayLayers = arrayLayers;
    imgInfo.format = format;
    imgInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imgInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    imgInfo.usage = usage;
    imgInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imgInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    if (vkCreateImage(m_device, &imgInfo, nullptr, &outImg.image) != VK_SUCCESS) return false;

    VkMemoryRequirements memReq{};
    vkGetImageMemoryRequirements(m_device, outImg.image, &memReq);
    uint32_t memType = FindMemoryType(memReq.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (memType == UINT32_MAX) return false;

    VkMemoryAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc.allocationSize = memReq.size;
    alloc.memoryTypeIndex = memType;
    if (vkAllocateMemory(m_device, &alloc, nullptr, &outImg.memory) != VK_SUCCESS) return false;
    vkBindImageMemory(m_device, outImg.image, outImg.memory, 0);

    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = outImg.image;
    viewInfo.viewType = viewType;
    viewInfo.format = format;
    viewInfo.subresourceRange.aspectMask = viewAspect;
    viewInfo.subresourceRange.baseMipLevel = 0;
    viewInfo.subresourceRange.levelCount = mipLevels;
    viewInfo.subresourceRange.baseArrayLayer = 0;
    viewInfo.subresourceRange.layerCount = arrayLayers;
    if (vkCreateImageView(m_device, &viewInfo, nullptr, &outImg.view) != VK_SUCCESS) return false;

    outImg.format = format;
    outImg.width = width;
    outImg.height = height;
    outImg.mipLevels = mipLevels;
    outImg.arrayLayers = arrayLayers;
    return true;
}

void VulkanContext::DestroyImage(GpuImage& img) {
    if (m_device == VK_NULL_HANDLE) return;
    if (img.view != VK_NULL_HANDLE) {
        vkDestroyImageView(m_device, img.view, nullptr);
        img.view = VK_NULL_HANDLE;
    }
    if (img.image != VK_NULL_HANDLE) {
        vkDestroyImage(m_device, img.image, nullptr);
        img.image = VK_NULL_HANDLE;
    }
    if (img.memory != VK_NULL_HANDLE) {
        vkFreeMemory(m_device, img.memory, nullptr);
        img.memory = VK_NULL_HANDLE;
    }
}

void VulkanContext::CmdTransitionImage(
    VkCommandBuffer cmd,
    VkImage image,
    VkImageAspectFlags aspect,
    VkImageLayout oldLayout,
    VkImageLayout newLayout,
    VkAccessFlags srcAccess,
    VkAccessFlags dstAccess,
    VkPipelineStageFlags srcStage,
    VkPipelineStageFlags dstStage,
    uint32_t baseMip,
    uint32_t levelCount,
    uint32_t baseLayer,
    uint32_t layerCount) {
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = aspect;
    barrier.subresourceRange.baseMipLevel = baseMip;
    barrier.subresourceRange.levelCount = levelCount;
    barrier.subresourceRange.baseArrayLayer = baseLayer;
    barrier.subresourceRange.layerCount = layerCount;
    barrier.srcAccessMask = srcAccess;
    barrier.dstAccessMask = dstAccess;

    vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
}

bool VulkanContext::UploadTexture2DWithMipmaps(
    const uint8_t* rgbaPixels,
    uint32_t width,
    uint32_t height,
    VkFormat format,
    GpuImage& outImg) {
    uint32_t mipLevels = 1;
    uint32_t dim = std::max(width, height);
    while (dim > 1) {
        dim >>= 1u;
        mipLevels++;
    }

    VkDeviceSize byteSize = static_cast<VkDeviceSize>(width) * static_cast<VkDeviceSize>(height) * 4u;
    GpuBuffer staging{};
    if (!CreateBuffer(byteSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      staging, true)) {
        return false;
    }
    std::memcpy(staging.mapped, rgbaPixels, static_cast<size_t>(byteSize));

    if (!CreateImage(width, height, mipLevels, 1, 0, format,
                     VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                     VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D, outImg)) {
        DestroyBuffer(staging);
        return false;
    }

    VkCommandBuffer cmd = BeginOneTimeCommands();
    CmdTransitionImage(cmd, outImg.image, VK_IMAGE_ASPECT_COLOR_BIT,
                       VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       0, VK_ACCESS_TRANSFER_WRITE_BIT,
                       VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       0, mipLevels, 0, 1);

    VkBufferImageCopy copyRegion{};
    copyRegion.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copyRegion.imageSubresource.mipLevel = 0;
    copyRegion.imageSubresource.baseArrayLayer = 0;
    copyRegion.imageSubresource.layerCount = 1;
    copyRegion.imageExtent = {width, height, 1};
    vkCmdCopyBufferToImage(cmd, staging.buffer, outImg.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copyRegion);

    int32_t mipW = static_cast<int32_t>(width);
    int32_t mipH = static_cast<int32_t>(height);
    for (uint32_t i = 1; i < mipLevels; ++i) {
        CmdTransitionImage(cmd, outImg.image, VK_IMAGE_ASPECT_COLOR_BIT,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                           VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                           i - 1, 1, 0, 1);

        VkImageBlit blit{};
        blit.srcOffsets[0] = {0, 0, 0};
        blit.srcOffsets[1] = {mipW, mipH, 1};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 0, 1};
        blit.dstOffsets[0] = {0, 0, 0};
        blit.dstOffsets[1] = {mipW > 1 ? mipW / 2 : 1, mipH > 1 ? mipH / 2 : 1, 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1};
        vkCmdBlitImage(cmd, outImg.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       outImg.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);

        CmdTransitionImage(cmd, outImg.image, VK_IMAGE_ASPECT_COLOR_BIT,
                           VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                           VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT,
                           VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                           i - 1, 1, 0, 1);

        if (mipW > 1) mipW /= 2;
        if (mipH > 1) mipH /= 2;
    }

    CmdTransitionImage(cmd, outImg.image, VK_IMAGE_ASPECT_COLOR_BIT,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                       VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                       VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                       mipLevels - 1, 1, 0, 1);
    EndOneTimeCommands(cmd);

    DestroyBuffer(staging);
    return true;
}

VkShaderModule VulkanContext::LoadShaderModuleFromFile(const std::string& spvPath) const {
    std::ifstream file(spvPath, std::ios::ate | std::ios::binary);
    if (!file.is_open()) return VK_NULL_HANDLE;
    size_t fileSize = static_cast<size_t>(file.tellg());
    if (fileSize == 0 || (fileSize % 4) != 0) return VK_NULL_HANDLE;

    std::vector<uint32_t> code(fileSize / 4);
    file.seekg(0);
    file.read(reinterpret_cast<char*>(code.data()), static_cast<std::streamsize>(fileSize));

    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = fileSize;
    info.pCode = code.data();

    VkShaderModule mod = VK_NULL_HANDLE;
    if (vkCreateShaderModule(m_device, &info, nullptr, &mod) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return mod;
}

bool VulkanContext::ReadbackSwapchainImage(uint32_t imageIndex, std::vector<uint8_t>& outPixels, bool& outIsBgra) {
    if (imageIndex >= m_swapchainImages.size()) return false;
    uint32_t w = m_swapchainExtent.width;
    uint32_t h = m_swapchainExtent.height;
    VkDeviceSize size = static_cast<VkDeviceSize>(w) * static_cast<VkDeviceSize>(h) * 4u;

    GpuBuffer readback{};
    if (!CreateBuffer(size, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      readback, true)) {
        return false;
    }

    // Wait for submitted frame fence before copying rendered swapchain image during --captures
    uint32_t completedSlot = (m_currentFrame + kFramesInFlight - 1) % kFramesInFlight;
    vkWaitForFences(m_device, 1, &m_inFlightFences[completedSlot], VK_TRUE, UINT64_MAX);

    VkCommandBuffer cmd = BeginOneTimeCommands();
    CmdTransitionImage(cmd, m_swapchainImages[imageIndex], VK_IMAGE_ASPECT_COLOR_BIT,
                       VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       VK_ACCESS_MEMORY_READ_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                       VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);

    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {w, h, 1};
    vkCmdCopyImageToBuffer(cmd, m_swapchainImages[imageIndex], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           readback.buffer, 1, &copy);

    CmdTransitionImage(cmd, m_swapchainImages[imageIndex], VK_IMAGE_ASPECT_COLOR_BIT,
                       VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                       VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_MEMORY_READ_BIT,
                       VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    EndOneTimeCommands(cmd);

    outPixels.resize(static_cast<size_t>(size));
    std::memcpy(outPixels.data(), readback.mapped, static_cast<size_t>(size));
    DestroyBuffer(readback);

    outIsBgra = (m_swapchainFormat == VK_FORMAT_B8G8R8A8_SRGB || m_swapchainFormat == VK_FORMAT_B8G8R8A8_UNORM);
    return true;
}

void VulkanContext::Shutdown() {
    if (m_device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(m_device);
        CleanupSwapchain();

        for (uint32_t i = 0; i < kFramesInFlight; ++i) {
            if (m_timestampPools[i] != VK_NULL_HANDLE) {
                vkDestroyQueryPool(m_device, m_timestampPools[i], nullptr);
                m_timestampPools[i] = VK_NULL_HANDLE;
            }
            if (m_imageAvailableSemaphores[i] != VK_NULL_HANDLE) {
                vkDestroySemaphore(m_device, m_imageAvailableSemaphores[i], nullptr);
                m_imageAvailableSemaphores[i] = VK_NULL_HANDLE;
            }
            if (m_inFlightFences[i] != VK_NULL_HANDLE) {
                vkDestroyFence(m_device, m_inFlightFences[i], nullptr);
                m_inFlightFences[i] = VK_NULL_HANDLE;
            }
            if (m_frameCmdPools[i] != VK_NULL_HANDLE) {
                vkDestroyCommandPool(m_device, m_frameCmdPools[i], nullptr);
                m_frameCmdPools[i] = VK_NULL_HANDLE;
            }
        }
        if (m_uploadCmdPool != VK_NULL_HANDLE) {
            vkDestroyCommandPool(m_device, m_uploadCmdPool, nullptr);
            m_uploadCmdPool = VK_NULL_HANDLE;
        }
        vkDestroyDevice(m_device, nullptr);
        m_device = VK_NULL_HANDLE;
    }

    if (m_surface != VK_NULL_HANDLE && m_instance != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
        m_surface = VK_NULL_HANDLE;
    }

    if (m_debugMessenger != VK_NULL_HANDLE && m_instance != VK_NULL_HANDLE) {
        auto pfnDestroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(m_instance, "vkDestroyDebugUtilsMessengerEXT"));
        if (pfnDestroy) {
            pfnDestroy(m_instance, m_debugMessenger, nullptr);
        }
        m_debugMessenger = VK_NULL_HANDLE;
    }

    if (m_instance != VK_NULL_HANDLE) {
        vkDestroyInstance(m_instance, nullptr);
        m_instance = VK_NULL_HANDLE;
    }
}

} // namespace bw
