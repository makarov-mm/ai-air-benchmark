// BREAKWATER - Vulkan foundation implementation (Vulkan 1.3 through the official C API).
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <vulkan/vulkan_core.h>
#include <vulkan/vulkan_win32.h>

#include <algorithm>
#include <cstring>

#include "core/util.h"
#include "render/vk_core.h"

namespace bw {

const char* vkResultText(VkResult r) {
    switch (r) {
        case VK_SUCCESS: return "VK_SUCCESS";
        case VK_NOT_READY: return "VK_NOT_READY";
        case VK_TIMEOUT: return "VK_TIMEOUT";
        case VK_INCOMPLETE: return "VK_INCOMPLETE";
        case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
        case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
        case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
        case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
        case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
        case VK_ERROR_MEMORY_MAP_FAILED: return "VK_ERROR_MEMORY_MAP_FAILED";
        case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
        case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
        case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
        case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
        case VK_ERROR_TOO_MANY_OBJECTS: return "VK_ERROR_TOO_MANY_OBJECTS";
        case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
        case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
        case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR: return "VK_ERROR_NATIVE_WINDOW_IN_USE_KHR";
        case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
        default: return "VK_ERROR (other)";
    }
}

const char* presentModeText(VkPresentModeKHR mode) {
    switch (mode) {
        case VK_PRESENT_MODE_IMMEDIATE_KHR: return "IMMEDIATE (no frame cap, tearing allowed)";
        case VK_PRESENT_MODE_MAILBOX_KHR: return "MAILBOX (no frame cap, no tearing)";
        case VK_PRESENT_MODE_FIFO_KHR: return "FIFO (vertical sync)";
        case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO_RELAXED";
        default: return "OTHER";
    }
}

namespace {

VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT,
                                             const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) {
    Gpu* gpu = static_cast<Gpu*>(user);
    const char* msg = (data && data->pMessage) ? data->pMessage : "(no message)";
    if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
        if (gpu) ++gpu->validationErrors;
        logError("Vulkan validation: %s", msg);
    } else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        if (gpu) ++gpu->validationWarnings;
        logWarn("Vulkan validation: %s", msg);
    }
    return VK_FALSE;
}

} // namespace

uint32_t Gpu::findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags flags) const {
    for (uint32_t i = 0; i < memoryProperties.memoryTypeCount; ++i) {
        if ((typeBits & (1u << i)) && (memoryProperties.memoryTypes[i].propertyFlags & flags) == flags) return i;
    }
    return UINT32_MAX;
}

bool Gpu::init(void* moduleHandle, void* windowHandle, bool wantValidation) {
    // ---- Instance ----
    std::vector<const char*> layers;
    std::vector<const char*> extensions = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
    validationEnabled = false;
    bool debugMessenger = false;
    if (wantValidation) {
        uint32_t count = 0;
        vkEnumerateInstanceLayerProperties(&count, nullptr);
        std::vector<VkLayerProperties> available(count);
        vkEnumerateInstanceLayerProperties(&count, available.data());
        for (const VkLayerProperties& l : available) {
            if (std::strcmp(l.layerName, "VK_LAYER_KHRONOS_validation") == 0) validationEnabled = true;
        }
        uint32_t extCount = 0;
        vkEnumerateInstanceExtensionProperties(nullptr, &extCount, nullptr);
        std::vector<VkExtensionProperties> instanceExtensions(extCount);
        vkEnumerateInstanceExtensionProperties(nullptr, &extCount, instanceExtensions.data());
        for (const VkExtensionProperties& e : instanceExtensions) {
            if (std::strcmp(e.extensionName, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0) debugMessenger = true;
        }
        if (validationEnabled) {
            layers.push_back("VK_LAYER_KHRONOS_validation");
            // The layer provides the debug extension itself when the loader does not list it.
            debugMessenger = true;
        } else if (debugMessenger) {
            // The layer is not listed for this process, but a layer inserted through the loader
            // environment (VK_INSTANCE_LAYERS) still reports through the debug messenger.
            logWarn("The Khronos validation layer is not listed for this process; messages from a layer inserted by the "
                    "Vulkan loader environment are still collected.");
        } else {
            logWarn("Vulkan validation layers were requested but are not installed; continuing without them.");
        }
        if (debugMessenger) extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "BREAKWATER";
    app.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    app.pEngineName = "BREAKWATER custom renderer";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    ici.enabledLayerCount = static_cast<uint32_t>(layers.size());
    ici.ppEnabledLayerNames = layers.empty() ? nullptr : layers.data();
    ici.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    ici.ppEnabledExtensionNames = extensions.data();
    VkResult r = vkCreateInstance(&ici, nullptr, &instance);
    if (r != VK_SUCCESS) {
        logError("Could not create a Vulkan 1.3 instance (%s, code %d). A Vulkan 1.3 capable graphics driver is required.", vkResultText(r), static_cast<int>(r));
        return false;
    }
    if (debugMessenger) {
        auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
        if (create) {
            VkDebugUtilsMessengerCreateInfoEXT dci{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
            dci.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
            dci.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
            dci.pfnUserCallback = debugCallback;
            dci.pUserData = this;
            VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
            if (create(instance, &dci, nullptr, &messenger) == VK_SUCCESS) m_debugMessenger = reinterpret_cast<void*>(messenger);
        }
        if (validationEnabled) logInfo("Vulkan validation layers enabled.");
    }
    validationMessenger = m_debugMessenger != nullptr;

    // ---- Surface ----
    VkWin32SurfaceCreateInfoKHR sci{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
    sci.hinstance = static_cast<HINSTANCE>(moduleHandle);
    sci.hwnd = static_cast<HWND>(windowHandle);
    r = vkCreateWin32SurfaceKHR(instance, &sci, nullptr, &surface);
    if (r != VK_SUCCESS) {
        logError("Could not create the Win32 Vulkan surface (%s, code %d).", vkResultText(r), static_cast<int>(r));
        return false;
    }

    // ---- Physical device ----
    uint32_t deviceCount = 0;
    vkEnumeratePhysicalDevices(instance, &deviceCount, nullptr);
    std::vector<VkPhysicalDevice> devices(deviceCount);
    vkEnumeratePhysicalDevices(instance, &deviceCount, devices.data());
    int bestScore = -1;
    for (VkPhysicalDevice pd : devices) {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(pd, &props);
        if (props.apiVersion < VK_API_VERSION_1_3) continue;
        uint32_t qCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qCount, nullptr);
        std::vector<VkQueueFamilyProperties> families(qCount);
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qCount, families.data());
        int family = -1;
        for (uint32_t i = 0; i < qCount; ++i) {
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(pd, i, surface, &present);
            if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) { family = static_cast<int>(i); break; }
        }
        if (family < 0) continue;
        VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        f2.pNext = &f13;
        vkGetPhysicalDeviceFeatures2(pd, &f2);
        if (!f13.dynamicRendering || !f13.synchronization2) continue;
        int score = 1;
        if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) score = 100;
        else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) score = 50;
        else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU) score = 20;
        if (score > bestScore) {
            bestScore = score;
            physical = pd;
            queueFamily = static_cast<uint32_t>(family);
            properties = props;
        }
    }
    if (physical == VK_NULL_HANDLE) {
        logError("No graphics device with Vulkan 1.3, dynamic rendering and presentation support was found.");
        return false;
    }
    vkGetPhysicalDeviceMemoryProperties(physical, &memoryProperties);
    deviceName = properties.deviceName;
    apiVersionText = formatString("%u.%u.%u", VK_VERSION_MAJOR(properties.apiVersion), VK_VERSION_MINOR(properties.apiVersion), VK_VERSION_PATCH(properties.apiVersion));
    driverVersionText = formatString("version code 0x%08X", properties.driverVersion);

    VkPhysicalDeviceFeatures supported{};
    vkGetPhysicalDeviceFeatures(physical, &supported);
    anisotropy = supported.samplerAnisotropy == VK_TRUE;
    depthClamp = supported.depthClamp == VK_TRUE;
    VkSampleCountFlags counts = properties.limits.framebufferColorSampleCounts & properties.limits.framebufferDepthSampleCounts;
    msaaSamples = (counts & VK_SAMPLE_COUNT_4_BIT) ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT;
    {
        VkPhysicalDeviceDriverProperties driver{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
        VkPhysicalDeviceDepthStencilResolveProperties dsr{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_STENCIL_RESOLVE_PROPERTIES};
        dsr.pNext = &driver;
        VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        p2.pNext = &dsr;
        vkGetPhysicalDeviceProperties2(physical, &p2);
        // The driver's own name and version text (for example a vendor's release number), with the raw code.
        driver.driverName[VK_MAX_DRIVER_NAME_SIZE - 1] = 0;
        driver.driverInfo[VK_MAX_DRIVER_INFO_SIZE - 1] = 0;
        if (driver.driverName[0] || driver.driverInfo[0]) {
            driverVersionText = formatString("%s %s (version code 0x%08X)", driver.driverName, driver.driverInfo, properties.driverVersion);
        }
        logInfo("Graphics device: %s (Vulkan %s, driver %s)", deviceName.c_str(), apiVersionText.c_str(), driverVersionText.c_str());
        if (dsr.supportedDepthResolveModes & VK_RESOLVE_MODE_SAMPLE_ZERO_BIT) depthResolveMode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
        else if (dsr.supportedDepthResolveModes & VK_RESOLVE_MODE_MIN_BIT) depthResolveMode = VK_RESOLVE_MODE_MIN_BIT;
        else { depthResolveMode = VK_RESOLVE_MODE_NONE; msaaSamples = VK_SAMPLE_COUNT_1_BIT; }
    }

    // ---- Logical device ----
    float priority = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = queueFamily;
    qci.queueCount = 1;
    qci.pQueuePriorities = &priority;
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    f13.dynamicRendering = VK_TRUE;
    f13.synchronization2 = VK_TRUE;
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    f2.pNext = &f13;
    f2.features.samplerAnisotropy = anisotropy ? VK_TRUE : VK_FALSE;
    f2.features.depthClamp = depthClamp ? VK_TRUE : VK_FALSE;
    const char* deviceExtensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.pNext = &f2;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = 1;
    dci.ppEnabledExtensionNames = deviceExtensions;
    r = vkCreateDevice(physical, &dci, nullptr, &device);
    if (r != VK_SUCCESS) {
        logError("Could not create the Vulkan device (%s, code %d).", vkResultText(r), static_cast<int>(r));
        return false;
    }
    vkGetDeviceQueue(device, queueFamily, 0, &queue);

    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = queueFamily;
    if (vkCreateCommandPool(device, &pci, nullptr, &pool) != VK_SUCCESS) return false;

    VkDescriptorPoolSize sizes[] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 16},
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 32},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 32},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 512},
    };
    VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpi.maxSets = 256;
    dpi.poolSizeCount = 4;
    dpi.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(device, &dpi, nullptr, &descriptorPool) != VK_SUCCESS) return false;
    return true;
}

void Gpu::shutdown() {
    if (device) vkDeviceWaitIdle(device);
    destroySwapchain();
    if (device) {
        for (VkPipeline p : pipelines) vkDestroyPipeline(device, p, nullptr);
        for (VkPipelineLayout l : pipelineLayouts) vkDestroyPipelineLayout(device, l, nullptr);
        for (VkDescriptorSetLayout l : setLayouts) vkDestroyDescriptorSetLayout(device, l, nullptr);
        for (VkSampler s : samplers) vkDestroySampler(device, s, nullptr);
        for (VkShaderModule m : shaderModules) vkDestroyShaderModule(device, m, nullptr);
        pipelines.clear(); pipelineLayouts.clear(); setLayouts.clear(); samplers.clear(); shaderModules.clear();
        if (descriptorPool) vkDestroyDescriptorPool(device, descriptorPool, nullptr);
        if (pool) vkDestroyCommandPool(device, pool, nullptr);
        vkDestroyDevice(device, nullptr);
    }
    if (surface) vkDestroySurfaceKHR(instance, surface, nullptr);
    if (m_debugMessenger && instance) {
        auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroy) destroy(instance, reinterpret_cast<VkDebugUtilsMessengerEXT>(m_debugMessenger), nullptr);
    }
    if (instance) vkDestroyInstance(instance, nullptr);
    device = VK_NULL_HANDLE;
    instance = VK_NULL_HANDLE;
    surface = VK_NULL_HANDLE;
    pool = VK_NULL_HANDLE;
    descriptorPool = VK_NULL_HANDLE;
    m_debugMessenger = nullptr;
}

bool Gpu::createSwapchain(uint32_t width, uint32_t height, bool vsync) {
    VkSurfaceCapabilitiesKHR caps{};
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface, &caps) != VK_SUCCESS) return false;
    VkExtent2D extent = caps.currentExtent;
    if (extent.width == UINT32_MAX) {
        extent.width = std::clamp(width, caps.minImageExtent.width, caps.maxImageExtent.width);
        extent.height = std::clamp(height, caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (extent.width == 0 || extent.height == 0) return false; // minimized

    uint32_t formatCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &formatCount, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &formatCount, formats.data());
    if (formats.empty()) return false;
    VkSurfaceFormatKHR chosen = formats[0];
    for (const VkSurfaceFormatKHR& f : formats) {
        if ((f.format == VK_FORMAT_B8G8R8A8_SRGB || f.format == VK_FORMAT_R8G8B8A8_SRGB) && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) { chosen = f; break; }
    }
    uint32_t modeCount = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(physical, surface, &modeCount, nullptr);
    std::vector<VkPresentModeKHR> modes(modeCount);
    vkGetPhysicalDeviceSurfacePresentModesKHR(physical, surface, &modeCount, modes.data());
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    if (!vsync) {
        // Uncapped presentation where supported: IMMEDIATE first, then MAILBOX.
        bool hasImmediate = false, hasMailbox = false;
        for (VkPresentModeKHR m : modes) {
            if (m == VK_PRESENT_MODE_IMMEDIATE_KHR) hasImmediate = true;
            if (m == VK_PRESENT_MODE_MAILBOX_KHR) hasMailbox = true;
        }
        if (hasImmediate) mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
        else if (hasMailbox) mode = VK_PRESENT_MODE_MAILBOX_KHR;
    }
    uint32_t imageCount = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && imageCount > caps.maxImageCount) imageCount = caps.maxImageCount;

    VkSwapchainKHR old = swapchain;
    VkSwapchainCreateInfoKHR sci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    sci.surface = surface;
    sci.minImageCount = imageCount;
    sci.imageFormat = chosen.format;
    sci.imageColorSpace = chosen.colorSpace;
    sci.imageExtent = extent;
    sci.imageArrayLayers = 1;
    sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    swapCanReadBack = (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
    if (swapCanReadBack) sci.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    sci.preTransform = caps.currentTransform;
    sci.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    sci.presentMode = mode;
    sci.clipped = VK_TRUE;
    sci.oldSwapchain = old;
    VkSwapchainKHR created = VK_NULL_HANDLE;
    VkResult r = vkCreateSwapchainKHR(device, &sci, nullptr, &created);
    if (r != VK_SUCCESS) {
        logError("Could not create the swapchain (%s, code %d).", vkResultText(r), static_cast<int>(r));
        return false;
    }
    for (VkImageView v : swapViews) vkDestroyImageView(device, v, nullptr);
    swapViews.clear();
    if (old) vkDestroySwapchainKHR(device, old, nullptr);
    swapchain = created;
    swapFormat = chosen.format;
    swapExtent = extent;
    presentMode = mode;
    uint32_t count = 0;
    vkGetSwapchainImagesKHR(device, swapchain, &count, nullptr);
    swapImages.resize(count);
    vkGetSwapchainImagesKHR(device, swapchain, &count, swapImages.data());
    for (VkImage img : swapImages) {
        VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vci.image = img;
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = swapFormat;
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkImageView view = VK_NULL_HANDLE;
        vkCreateImageView(device, &vci, nullptr, &view);
        swapViews.push_back(view);
    }
    // The previous swapchain is gone, so nothing holds its presentation semaphores any more.
    for (VkSemaphore s : swapPresentReady) vkDestroySemaphore(device, s, nullptr);
    swapPresentReady.assign(swapImages.size(), VK_NULL_HANDLE);
    for (VkSemaphore& s : swapPresentReady) {
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        if (vkCreateSemaphore(device, &si, nullptr, &s) != VK_SUCCESS) return false;
    }
    return true;
}

void Gpu::destroySwapchain() {
    if (!device) return;
    for (VkImageView v : swapViews) vkDestroyImageView(device, v, nullptr);
    swapViews.clear();
    swapImages.clear();
    if (swapchain) vkDestroySwapchainKHR(device, swapchain, nullptr);
    swapchain = VK_NULL_HANDLE;
    for (VkSemaphore s : swapPresentReady) {
        if (s) vkDestroySemaphore(device, s, nullptr);
    }
    swapPresentReady.clear();
}

VkImageView Gpu::createView(const GpuImage& img, VkImageViewType type, uint32_t baseMip, uint32_t mipCount, uint32_t baseLayer, uint32_t layerCount) {
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = img.image;
    vci.viewType = type;
    vci.format = img.format;
    vci.subresourceRange = {img.aspect, baseMip, mipCount, baseLayer, layerCount};
    VkImageView view = VK_NULL_HANDLE;
    if (vkCreateImageView(device, &vci, nullptr, &view) != VK_SUCCESS) return VK_NULL_HANDLE;
    return view;
}

bool Gpu::createImage(const ImageDesc& d, GpuImage& out) {
    out = GpuImage{};
    bool isDepth = d.format == VK_FORMAT_D32_SFLOAT || d.format == VK_FORMAT_D16_UNORM;
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = d.depth > 1 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    ici.format = d.format;
    ici.extent = {d.width, d.height, d.depth};
    ici.mipLevels = d.mips;
    ici.arrayLayers = d.layers;
    ici.samples = d.samples;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = d.usage;
    ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (d.cube) ici.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    VkResult r = vkCreateImage(device, &ici, nullptr, &out.image);
    if (r != VK_SUCCESS) {
        logError("Image creation failed (%s, code %d, %ux%u format %d).", vkResultText(r), static_cast<int>(r), d.width, d.height, static_cast<int>(d.format));
        return false;
    }
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(device, out.image, &req);
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mai.memoryTypeIndex == UINT32_MAX) mai.memoryTypeIndex = findMemoryType(req.memoryTypeBits, 0);
    r = vkAllocateMemory(device, &mai, nullptr, &out.memory);
    if (r != VK_SUCCESS) {
        logError("Image memory allocation failed (%s, code %d, %llu bytes).", vkResultText(r), static_cast<int>(r), static_cast<unsigned long long>(req.size));
        vkDestroyImage(device, out.image, nullptr);
        out.image = VK_NULL_HANDLE;
        return false;
    }
    vkBindImageMemory(device, out.image, out.memory, 0);
    out.format = d.format;
    out.width = d.width; out.height = d.height; out.depth = d.depth;
    out.layers = d.layers; out.mips = d.mips;
    out.samples = d.samples;
    out.aspect = isDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    out.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImageViewType type = VK_IMAGE_VIEW_TYPE_2D;
    if (d.depth > 1) type = VK_IMAGE_VIEW_TYPE_3D;
    else if (d.cube) type = VK_IMAGE_VIEW_TYPE_CUBE;
    else if (d.layers > 1 || d.arrayView) type = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    out.view = createView(out, type, 0, d.mips, 0, d.layers);
    return out.view != VK_NULL_HANDLE;
}

void Gpu::destroyImage(GpuImage& img) {
    if (!device) return;
    for (VkImageView v : img.subViews) vkDestroyImageView(device, v, nullptr);
    img.subViews.clear();
    if (img.view) vkDestroyImageView(device, img.view, nullptr);
    if (img.image) vkDestroyImage(device, img.image, nullptr);
    if (img.memory) vkFreeMemory(device, img.memory, nullptr);
    img = GpuImage{};
}

bool Gpu::createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, bool hostVisible, GpuBuffer& out) {
    out = GpuBuffer{};
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = size;
    bci.usage = usage;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkResult r = vkCreateBuffer(device, &bci, nullptr, &out.buffer);
    if (r != VK_SUCCESS) {
        logError("Buffer creation failed (%s, code %d, %llu bytes).", vkResultText(r), static_cast<int>(r), static_cast<unsigned long long>(size));
        return false;
    }
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device, out.buffer, &req);
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    VkMemoryPropertyFlags flags = hostVisible ? (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    mai.memoryTypeIndex = findMemoryType(req.memoryTypeBits, flags);
    if (mai.memoryTypeIndex == UINT32_MAX && !hostVisible) mai.memoryTypeIndex = findMemoryType(req.memoryTypeBits, 0);
    if (mai.memoryTypeIndex == UINT32_MAX) {
        logError("No suitable memory type for a buffer of %llu bytes.", static_cast<unsigned long long>(size));
        return false;
    }
    r = vkAllocateMemory(device, &mai, nullptr, &out.memory);
    if (r != VK_SUCCESS) {
        logError("Buffer memory allocation failed (%s, code %d).", vkResultText(r), static_cast<int>(r));
        return false;
    }
    vkBindBufferMemory(device, out.buffer, out.memory, 0);
    out.size = size;
    if (hostVisible) vkMapMemory(device, out.memory, 0, VK_WHOLE_SIZE, 0, &out.mapped);
    return true;
}

void Gpu::destroyBuffer(GpuBuffer& buf) {
    if (!device) return;
    if (buf.mapped) vkUnmapMemory(device, buf.memory);
    if (buf.buffer) vkDestroyBuffer(device, buf.buffer, nullptr);
    if (buf.memory) vkFreeMemory(device, buf.memory, nullptr);
    buf = GpuBuffer{};
}

VkCommandBuffer Gpu::beginOneTime() {
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = pool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(device, &ai, &cmd);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);
    return cmd;
}

void Gpu::endOneTime(VkCommandBuffer cmd) {
    vkEndCommandBuffer(cmd);
    VkCommandBufferSubmitInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cbi.commandBuffer = cmd;
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.commandBufferInfoCount = 1;
    si.pCommandBufferInfos = &cbi;
    vkQueueSubmit2(queue, 1, &si, VK_NULL_HANDLE);
    vkQueueWaitIdle(queue); // start-up and resize paths only, never in the frame loop
    vkFreeCommandBuffers(device, pool, 1, &cmd);
}

void Gpu::barrier(VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect, VkImageLayout oldLayout, VkImageLayout newLayout,
                  uint32_t baseMip, uint32_t mipCount, uint32_t baseLayer, uint32_t layerCount) {
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.srcAccessMask = oldLayout == VK_IMAGE_LAYOUT_UNDEFINED ? 0 : (VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.oldLayout = oldLayout;
    b.newLayout = newLayout;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {aspect, baseMip, mipCount, baseLayer, layerCount};
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd, &dep);
}

void Gpu::transition(VkCommandBuffer cmd, GpuImage& img, VkImageLayout newLayout) {
    if (img.layout == newLayout) return;
    barrier(cmd, img.image, img.aspect, img.layout, newLayout, 0, img.mips, 0, img.layers);
    img.layout = newLayout;
}

bool Gpu::uploadBuffer(GpuBuffer& dst, const void* data, size_t bytes) {
    if (bytes == 0) return true;
    GpuBuffer staging;
    if (!createBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, staging)) return false;
    std::memcpy(staging.mapped, data, bytes);
    VkCommandBuffer cmd = beginOneTime();
    VkBufferCopy region{0, 0, bytes};
    vkCmdCopyBuffer(cmd, staging.buffer, dst.buffer, 1, &region);
    endOneTime(cmd);
    destroyBuffer(staging);
    return true;
}

bool Gpu::uploadImage(GpuImage& img, const void* pixels, size_t bytes, bool generateMips) {
    GpuBuffer staging;
    if (!createBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, staging)) return false;
    std::memcpy(staging.mapped, pixels, bytes);
    VkCommandBuffer cmd = beginOneTime();
    barrier(cmd, img.image, img.aspect, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, img.mips, 0, img.layers);
    VkBufferImageCopy region{};
    region.imageSubresource = {img.aspect, 0, 0, img.layers};
    region.imageExtent = {img.width, img.height, img.depth};
    vkCmdCopyBufferToImage(cmd, staging.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    if (generateMips && img.mips > 1) {
        int32_t w = static_cast<int32_t>(img.width), h = static_cast<int32_t>(img.height);
        for (uint32_t m = 1; m < img.mips; ++m) {
            barrier(cmd, img.image, img.aspect, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m - 1, 1, 0, img.layers);
            int32_t nw = w > 1 ? w / 2 : 1, nh = h > 1 ? h / 2 : 1;
            VkImageBlit blit{};
            blit.srcSubresource = {img.aspect, m - 1, 0, img.layers};
            blit.srcOffsets[1] = {w, h, 1};
            blit.dstSubresource = {img.aspect, m, 0, img.layers};
            blit.dstOffsets[1] = {nw, nh, 1};
            vkCmdBlitImage(cmd, img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
            barrier(cmd, img.image, img.aspect, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, m - 1, 1, 0, img.layers);
            w = nw; h = nh;
        }
        barrier(cmd, img.image, img.aspect, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, img.mips - 1, 1, 0, img.layers);
    } else {
        barrier(cmd, img.image, img.aspect, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, img.mips, 0, img.layers);
    }
    endOneTime(cmd);
    img.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    destroyBuffer(staging);
    return true;
}

VkShaderModule Gpu::loadShader(const std::string& path) {
    std::vector<uint8_t> bytes;
    if (!readFileBytes(path, bytes) || bytes.size() < 4 || (bytes.size() % 4) != 0) {
        logError("Could not read the compiled shader '%s'. Run build.bat to compile the shaders.", path.c_str());
        return VK_NULL_HANDLE;
    }
    std::vector<uint32_t> words(bytes.size() / 4);
    std::memcpy(words.data(), bytes.data(), bytes.size());
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = bytes.size();
    ci.pCode = words.data();
    VkShaderModule module = VK_NULL_HANDLE;
    VkResult r = vkCreateShaderModule(device, &ci, nullptr, &module);
    if (r != VK_SUCCESS) {
        logError("Shader module creation failed for '%s' (%s, code %d).", path.c_str(), vkResultText(r), static_cast<int>(r));
        return VK_NULL_HANDLE;
    }
    shaderModules.push_back(module);
    return module;
}

VkSampler Gpu::createSampler(VkFilter filter, VkSamplerAddressMode address, bool anisotropic, bool compare, float maxLod) {
    VkSamplerCreateInfo ci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    ci.magFilter = filter;
    ci.minFilter = filter;
    ci.mipmapMode = filter == VK_FILTER_LINEAR ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    ci.addressModeU = address;
    ci.addressModeV = address;
    ci.addressModeW = address;
    ci.anisotropyEnable = (anisotropic && anisotropy) ? VK_TRUE : VK_FALSE;
    ci.maxAnisotropy = (anisotropic && anisotropy) ? std::min(8.0f, properties.limits.maxSamplerAnisotropy) : 1.0f;
    ci.compareEnable = compare ? VK_TRUE : VK_FALSE;
    ci.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    ci.minLod = 0.0f;
    ci.maxLod = maxLod;
    ci.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    VkSampler s = VK_NULL_HANDLE;
    vkCreateSampler(device, &ci, nullptr, &s);
    samplers.push_back(s);
    return s;
}

VkDescriptorSetLayout Gpu::createSetLayout(const std::vector<VkDescriptorSetLayoutBinding>& bindings) {
    VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    ci.bindingCount = static_cast<uint32_t>(bindings.size());
    ci.pBindings = bindings.data();
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    vkCreateDescriptorSetLayout(device, &ci, nullptr, &layout);
    setLayouts.push_back(layout);
    return layout;
}

VkPipelineLayout Gpu::createPipelineLayout(const std::vector<VkDescriptorSetLayout>& sets, uint32_t pushConstantBytes, VkShaderStageFlags pushStages) {
    VkPushConstantRange range{pushStages, 0, pushConstantBytes};
    VkPipelineLayoutCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    ci.setLayoutCount = static_cast<uint32_t>(sets.size());
    ci.pSetLayouts = sets.data();
    ci.pushConstantRangeCount = pushConstantBytes > 0 ? 1u : 0u;
    ci.pPushConstantRanges = pushConstantBytes > 0 ? &range : nullptr;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    vkCreatePipelineLayout(device, &ci, nullptr, &layout);
    pipelineLayouts.push_back(layout);
    return layout;
}

VkDescriptorSet Gpu::allocateSet(VkDescriptorSetLayout layout) {
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = descriptorPool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &layout;
    VkDescriptorSet set = VK_NULL_HANDLE;
    VkResult r = vkAllocateDescriptorSets(device, &ai, &set);
    if (r != VK_SUCCESS) logError("Descriptor set allocation failed (%s, code %d).", vkResultText(r), static_cast<int>(r));
    return set;
}

VkPipeline Gpu::createPipeline(const PipelineDesc& d) {
    if (d.vs == VK_NULL_HANDLE) return VK_NULL_HANDLE;
    VkPipelineShaderStageCreateInfo stages[2]{};
    uint32_t stageCount = 1;
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = d.vs;
    stages[0].pName = "main";
    if (d.fs != VK_NULL_HANDLE) {
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = d.fs;
        stages[1].pName = "main";
        stageCount = 2;
    }
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vi.vertexBindingDescriptionCount = static_cast<uint32_t>(d.bindings.size());
    vi.pVertexBindingDescriptions = d.bindings.empty() ? nullptr : d.bindings.data();
    vi.vertexAttributeDescriptionCount = static_cast<uint32_t>(d.attributes.size());
    vi.pVertexAttributeDescriptions = d.attributes.empty() ? nullptr : d.attributes.data();
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = d.topology;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = d.cull;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    rs.depthBiasEnable = d.depthBias ? VK_TRUE : VK_FALSE;
    rs.depthBiasConstantFactor = d.depthBiasConstant;
    rs.depthBiasSlopeFactor = d.depthBiasSlope;
    rs.depthClampEnable = (d.depthClamp && depthClamp) ? VK_TRUE : VK_FALSE;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = d.samples;
    ms.alphaToCoverageEnable = d.alphaToCoverage ? VK_TRUE : VK_FALSE;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = d.depthTest ? VK_TRUE : VK_FALSE;
    ds.depthWriteEnable = (d.depthTest && d.depthWrite) ? VK_TRUE : VK_FALSE;
    ds.depthCompareOp = d.depthCompare;
    ds.minDepthBounds = 0.0f;
    ds.maxDepthBounds = 1.0f;
    std::vector<VkPipelineColorBlendAttachmentState> blends(d.colorFormats.size());
    for (VkPipelineColorBlendAttachmentState& b : blends) {
        b.colorWriteMask = d.colorWriteMask;
        switch (d.blend) {
            case BlendMode::Alpha:
                b.blendEnable = VK_TRUE;
                b.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                b.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                b.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                b.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                break;
            case BlendMode::Premultiplied:
                b.blendEnable = VK_TRUE;
                b.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
                b.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                b.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                b.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                break;
            case BlendMode::Additive:
                b.blendEnable = VK_TRUE;
                b.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
                b.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
                b.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                b.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                break;
            case BlendMode::Multiply:
                b.blendEnable = VK_TRUE;
                b.srcColorBlendFactor = VK_BLEND_FACTOR_ZERO;
                b.dstColorBlendFactor = VK_BLEND_FACTOR_SRC_COLOR;
                b.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
                b.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                break;
            default:
                b.blendEnable = VK_FALSE;
                break;
        }
        b.colorBlendOp = VK_BLEND_OP_ADD;
        b.alphaBlendOp = VK_BLEND_OP_ADD;
    }
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = static_cast<uint32_t>(blends.size());
    cb.pAttachments = blends.empty() ? nullptr : blends.data();
    VkDynamicState dynamics[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dynamics;
    VkPipelineRenderingCreateInfo rci{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rci.colorAttachmentCount = static_cast<uint32_t>(d.colorFormats.size());
    rci.pColorAttachmentFormats = d.colorFormats.empty() ? nullptr : d.colorFormats.data();
    rci.depthAttachmentFormat = d.depthFormat;

    VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    ci.pNext = &rci;
    ci.stageCount = stageCount;
    ci.pStages = stages;
    ci.pVertexInputState = &vi;
    ci.pInputAssemblyState = &ia;
    ci.pViewportState = &vp;
    ci.pRasterizationState = &rs;
    ci.pMultisampleState = &ms;
    ci.pDepthStencilState = &ds;
    ci.pColorBlendState = &cb;
    ci.pDynamicState = &dyn;
    ci.layout = d.layout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkResult r = vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &pipeline);
    if (r != VK_SUCCESS) {
        logError("Graphics pipeline creation failed (%s, code %d).", vkResultText(r), static_cast<int>(r));
        return VK_NULL_HANDLE;
    }
    pipelines.push_back(pipeline);
    return pipeline;
}

} // namespace bw
