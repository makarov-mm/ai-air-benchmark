#include "render/gpu.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>

#include "core/log.h"

namespace bw {
namespace {

constexpr VkDeviceSize kBlockSize = 96ull << 20;

// Descriptor bindings, identical to shaders/common.glsl
enum Binding : uint32_t { kTexture2D, kTexture3D, kTextureCube, kTexture2DArray, kTexture2DMS, kSamplers, kStorage2D, kStorage3D, kStorage2DArray, kBindingCount };
constexpr uint32_t kBindingSizes[kBindingCount] = {Gpu::kMaxTextures, 32, 16, 32, 8, static_cast<uint32_t>(SamplerSlot::Count), 256, 32, 64};
constexpr VkDescriptorType kBindingTypes[kBindingCount] = {
    VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
    VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_SAMPLER, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
    VK_DESCRIPTOR_TYPE_STORAGE_IMAGE};

constexpr uint32_t kPushSize = 128;

/// Adds the lifetime of a scope to a total in milliseconds.
class WaitTimer {
public:
    explicit WaitTimer(double& total) : total_(total) {}
    ~WaitTimer() { total_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin_).count(); }
    WaitTimer(const WaitTimer&) = delete;
    WaitTimer& operator=(const WaitTimer&) = delete;

private:
    double& total_;
    std::chrono::steady_clock::time_point begin_{std::chrono::steady_clock::now()};
};

VkDeviceSize AlignUp(VkDeviceSize v, VkDeviceSize a) { return (v + a - 1) / a * a; }

bool IsDepth(VkFormat format) { return format == VK_FORMAT_D32_SFLOAT || format == VK_FORMAT_D16_UNORM; }
VkImageAspectFlags AspectOf(VkFormat format) { return IsDepth(format) ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT; }

VKAPI_ATTR VkBool32 VKAPI_CALL OnValidation(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT,
                                            const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) {
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        static_cast<Gpu*>(user)->CountValidationMessage();
        WriteLog(severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? LogLevel::Error : LogLevel::Warning, std::format("Validation: {}", data->pMessage));
    }
    return VK_FALSE;
}

}  // namespace

void CheckVk(VkResult result, const char* what) {
    if (result >= 0) return;
    const std::string message = std::format("Vulkan call failed: {} returned {} ({}).", what, VulkanResultName(result), static_cast<int>(result));
    LogError("{}", message);
    throw std::runtime_error(message);
}

// ---------------------------------------------------------------------------------------------------------------------
// Device creation

std::string Gpu::Initialize(HINSTANCE instance, HWND window, const std::string& shaderDirectory, const std::string& cacheFile, const GpuOptions& options) {
    shaderDirectory_ = shaderDirectory;
    cacheFile_ = cacheFile;
    vsync_ = options.vsync;
    if (std::string error = LoadVulkanLoader(); !error.empty()) return error;

    uint32_t version = 0;
    vkEnumerateInstanceVersion(&version);
    if (version < VK_API_VERSION_1_3) return "The installed graphics driver does not support Vulkan 1.3. Update the driver.";

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "BREAKWATER";
    app.applicationVersion = 1;
    app.pEngineName = "BREAKWATER";
    app.engineVersion = 1;
    app.apiVersion = VK_API_VERSION_1_3;

    std::vector<const char*> extensions{VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
    std::vector<const char*> layers;
    bool debug = false;
    if (options.validation) {
        uint32_t count = 0;
        vkEnumerateInstanceLayerProperties(&count, nullptr);
        std::vector<VkLayerProperties> available(count);
        vkEnumerateInstanceLayerProperties(&count, available.data());
        for (const VkLayerProperties& layer : available) {
            if (std::strcmp(layer.layerName, "VK_LAYER_KHRONOS_validation") == 0) debug = true;
        }
        if (debug) {
            layers.push_back("VK_LAYER_KHRONOS_validation");
            extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            LogInfo("Vulkan validation layer enabled.");
        } else {
            LogWarning("Vulkan validation layer is not installed. Continuing without it.");
        }
    }
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    info.enabledLayerCount = static_cast<uint32_t>(layers.size());
    info.ppEnabledLayerNames = layers.data();
    if (const VkResult result = vkCreateInstance(&info, nullptr, &instance_); result != VK_SUCCESS) {
        return std::format("The Vulkan instance could not be created: {}.", VulkanResultName(result));
    }
    if (!LoadInstanceFunctions(instance_)) return "The Vulkan instance is missing required functions.";
    if (debug && vkCreateDebugUtilsMessengerEXT) {
        VkDebugUtilsMessengerCreateInfoEXT messenger{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        messenger.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        messenger.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT;
        messenger.pfnUserCallback = OnValidation;
        messenger.pUserData = this;
        vkCreateDebugUtilsMessengerEXT(instance_, &messenger, nullptr, &messenger_);
    }

    VkWin32SurfaceCreateInfoKHR surface{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
    surface.hinstance = instance;
    surface.hwnd = window;
    if (const VkResult result = vkCreateWin32SurfaceKHR(instance_, &surface, nullptr, &surface_); result != VK_SUCCESS) {
        return std::format("The Vulkan window surface could not be created: {}.", VulkanResultName(result));
    }
    if (std::string error = CreateDevice(options); !error.empty()) return error;

    std::vector<char> cache;
    if (std::ifstream file(cacheFile_, std::ios::binary); file) cache.assign(std::istreambuf_iterator<char>(file), {});
    VkPipelineCacheCreateInfo cacheInfo{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    cacheInfo.initialDataSize = cache.size();
    cacheInfo.pInitialData = cache.data();
    if (vkCreatePipelineCache(device_, &cacheInfo, nullptr, &pipelineCache_) != VK_SUCCESS) {
        cacheInfo.initialDataSize = 0;
        CheckVk(vkCreatePipelineCache(device_, &cacheInfo, nullptr, &pipelineCache_), "vkCreatePipelineCache");
    }
    CreateDescriptors();
    CreateSamplers();
    CreateFrames();
    if (!CreateSwapchain()) swapchainDirty_ = true;
    return {};
}

std::string Gpu::CreateDevice(const GpuOptions& options) {
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance_, &count, nullptr);
    if (count == 0) return "No Vulkan capable graphics device was found.";
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(instance_, &count, devices.data());

    int bestScore = -1;
    std::string rejected;
    for (uint32_t i = 0; i < count; ++i) {
        VkPhysicalDeviceVulkan12Properties p12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
        VkPhysicalDeviceProperties2 properties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        properties.pNext = &p12;
        vkGetPhysicalDeviceProperties2(devices[i], &properties);
        if (properties.properties.apiVersion < VK_API_VERSION_1_3) {
            rejected += std::format(" {} supports only Vulkan {}.{}.", properties.properties.deviceName, VK_VERSION_MAJOR(properties.properties.apiVersion),
                                    VK_VERSION_MINOR(properties.properties.apiVersion));
            continue;
        }
        VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        f12.pNext = &f13;
        VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        features.pNext = &f12;
        vkGetPhysicalDeviceFeatures2(devices[i], &features);
        const bool capable = f13.dynamicRendering && f13.synchronization2 && f13.maintenance4 && f13.shaderDemoteToHelperInvocation && f12.descriptorIndexing && f12.runtimeDescriptorArray &&
                             f12.descriptorBindingPartiallyBound && f12.descriptorBindingSampledImageUpdateAfterBind &&
                             f12.descriptorBindingStorageImageUpdateAfterBind && f12.shaderSampledImageArrayNonUniformIndexing && f12.bufferDeviceAddress &&
                             f12.scalarBlockLayout && f12.hostQueryReset && features.features.samplerAnisotropy && features.features.sampleRateShading &&
                             features.features.shaderStorageImageWriteWithoutFormat && features.features.shaderStorageImageReadWithoutFormat &&
                             features.features.depthClamp;
        uint32_t familyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &familyCount, nullptr);
        std::vector<VkQueueFamilyProperties> families(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &familyCount, families.data());
        uint32_t graphics = UINT32_MAX, present = UINT32_MAX;
        for (uint32_t f = 0; f < familyCount; ++f) {
            VkBool32 supported = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(devices[i], f, surface_, &supported);
            const bool draws = (families[f].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (families[f].queueFlags & VK_QUEUE_COMPUTE_BIT);
            if (draws && supported) {
                graphics = present = f;
                break;
            }
            if (draws && graphics == UINT32_MAX) graphics = f;
            if (supported && present == UINT32_MAX) present = f;
        }
        if (!capable || graphics == UINT32_MAX || present == UINT32_MAX) {
            rejected += std::format(" {} lacks required features.", properties.properties.deviceName);
            continue;
        }
        VkPhysicalDeviceMemoryProperties memory{};
        vkGetPhysicalDeviceMemoryProperties(devices[i], &memory);
        VkDeviceSize local = 0;
        for (uint32_t h = 0; h < memory.memoryHeapCount; ++h) {
            if (memory.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) local = std::max(local, memory.memoryHeaps[h].size);
        }
        int score = static_cast<int>(local >> 28);
        if (properties.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) score += 10000;
        if (properties.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) score += 5000;
        if (static_cast<int>(i) == options.preferredDevice) score += 100000;
        LogInfo("Graphics device {}: {}, {} MB local memory", i, properties.properties.deviceName, local >> 20);
        if (score > bestScore) {
            bestScore = score;
            physical_ = devices[i];
            properties_ = properties.properties;
            memoryProperties_ = memory;
            graphicsFamily_ = graphics;
            presentFamily_ = present;
            driver_ = std::format("{} {}", p12.driverName, p12.driverInfo);
        }
    }
    if (bestScore < 0) return "No graphics device meets the requirements (Vulkan 1.3 with dynamic rendering and descriptor indexing)." + rejected;
    LogInfo("Selected {} ({})", properties_.deviceName, driver_);

    const float priority = 1.0f;
    std::vector<VkDeviceQueueCreateInfo> queues;
    for (const uint32_t family : {graphicsFamily_, presentFamily_}) {
        if (!queues.empty() && queues[0].queueFamilyIndex == family) continue;
        VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        queue.queueFamilyIndex = family;
        queue.queueCount = 1;
        queue.pQueuePriorities = &priority;
        queues.push_back(queue);
    }
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    f13.dynamicRendering = f13.synchronization2 = f13.maintenance4 = f13.shaderDemoteToHelperInvocation = VK_TRUE;
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    f12.pNext = &f13;
    f12.descriptorIndexing = f12.runtimeDescriptorArray = f12.descriptorBindingPartiallyBound = VK_TRUE;
    f12.descriptorBindingSampledImageUpdateAfterBind = f12.descriptorBindingStorageImageUpdateAfterBind = VK_TRUE;
    f12.shaderSampledImageArrayNonUniformIndexing = f12.bufferDeviceAddress = f12.scalarBlockLayout = f12.hostQueryReset = VK_TRUE;
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    features.pNext = &f12;
    features.features.samplerAnisotropy = features.features.sampleRateShading = features.features.depthClamp = VK_TRUE;
    features.features.shaderStorageImageWriteWithoutFormat = features.features.shaderStorageImageReadWithoutFormat = VK_TRUE;
    const char* extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    info.pNext = &features;
    info.queueCreateInfoCount = static_cast<uint32_t>(queues.size());
    info.pQueueCreateInfos = queues.data();
    info.enabledExtensionCount = 1;
    info.ppEnabledExtensionNames = extensions;
    if (const VkResult result = vkCreateDevice(physical_, &info, nullptr, &device_); result != VK_SUCCESS) {
        return std::format("The graphics device could not be opened: {}.", VulkanResultName(result));
    }
    if (!LoadDeviceFunctions(device_)) return "The graphics driver is missing required Vulkan 1.3 functions.";
    vkGetDeviceQueue(device_, graphicsFamily_, 0, &graphicsQueue_);
    vkGetDeviceQueue(device_, presentFamily_, 0, &presentQueue_);
    return {};
}

void Gpu::CreateDescriptors() {
    std::array<VkDescriptorSetLayoutBinding, kBindingCount> bindings{};
    std::array<VkDescriptorBindingFlags, kBindingCount> flags{};
    std::array<VkDescriptorPoolSize, kBindingCount> sizes{};
    for (uint32_t i = 0; i < kBindingCount; ++i) {
        bindings[i] = {i, kBindingTypes[i], kBindingSizes[i], VK_SHADER_STAGE_ALL, nullptr};
        flags[i] = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
        if (kBindingTypes[i] != VK_DESCRIPTOR_TYPE_SAMPLER) flags[i] |= VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT;
        sizes[i] = {kBindingTypes[i], kBindingSizes[i]};
    }
    VkDescriptorSetLayoutBindingFlagsCreateInfo flagInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
    flagInfo.bindingCount = kBindingCount;
    flagInfo.pBindingFlags = flags.data();
    VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    layout.pNext = &flagInfo;
    layout.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
    layout.bindingCount = kBindingCount;
    layout.pBindings = bindings.data();
    CheckVk(vkCreateDescriptorSetLayout(device_, &layout, nullptr, &setLayout_), "vkCreateDescriptorSetLayout");

    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    pool.maxSets = 1;
    pool.poolSizeCount = kBindingCount;
    pool.pPoolSizes = sizes.data();
    CheckVk(vkCreateDescriptorPool(device_, &pool, nullptr, &descriptorPool_), "vkCreateDescriptorPool");
    VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocate.descriptorPool = descriptorPool_;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &setLayout_;
    CheckVk(vkAllocateDescriptorSets(device_, &allocate, &set_), "vkAllocateDescriptorSets");

    const VkPushConstantRange range{VK_SHADER_STAGE_ALL, 0, kPushSize};
    VkPipelineLayoutCreateInfo pipeline{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pipeline.setLayoutCount = 1;
    pipeline.pSetLayouts = &setLayout_;
    pipeline.pushConstantRangeCount = 1;
    pipeline.pPushConstantRanges = &range;
    CheckVk(vkCreatePipelineLayout(device_, &pipeline, nullptr, &pipelineLayout_), "vkCreatePipelineLayout");
}

void Gpu::CreateSamplers() {
    const auto make = [&](SamplerSlot slot, VkFilter filter, VkSamplerAddressMode u, VkSamplerAddressMode v, bool anisotropic, bool compare) {
        VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        info.magFilter = info.minFilter = filter;
        info.mipmapMode = filter == VK_FILTER_LINEAR ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        info.addressModeU = u;
        info.addressModeV = v;
        info.addressModeW = v;
        info.maxLod = VK_LOD_CLAMP_NONE;
        info.anisotropyEnable = anisotropic ? VK_TRUE : VK_FALSE;
        info.maxAnisotropy = std::min(8.0f, properties_.limits.maxSamplerAnisotropy);
        info.compareEnable = compare ? VK_TRUE : VK_FALSE;
        info.compareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
        info.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
        const size_t i = static_cast<size_t>(slot);
        CheckVk(vkCreateSampler(device_, &info, nullptr, &samplers_[i]), "vkCreateSampler");
        VkDescriptorImageInfo image{samplers_[i], VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = set_;
        write.dstBinding = kSamplers;
        write.dstArrayElement = static_cast<uint32_t>(i);
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        write.pImageInfo = &image;
        vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    };
    constexpr VkSamplerAddressMode repeat = VK_SAMPLER_ADDRESS_MODE_REPEAT, clamp = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, border = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    make(SamplerSlot::LinearRepeat, VK_FILTER_LINEAR, repeat, repeat, false, false);
    make(SamplerSlot::LinearClamp, VK_FILTER_LINEAR, clamp, clamp, false, false);
    make(SamplerSlot::NearestClamp, VK_FILTER_NEAREST, clamp, clamp, false, false);
    make(SamplerSlot::AnisotropicRepeat, VK_FILTER_LINEAR, repeat, repeat, true, false);
    make(SamplerSlot::ShadowCompare, VK_FILTER_LINEAR, border, border, false, true);
    make(SamplerSlot::AnisotropicClamp, VK_FILTER_LINEAR, clamp, clamp, true, false);
    make(SamplerSlot::LinearRepeatClampV, VK_FILTER_LINEAR, repeat, clamp, false, false);
}

void Gpu::CreateFrames() {
    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.queueFamilyIndex = graphicsFamily_;
    VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    CheckVk(vkCreateCommandPool(device_, &pool, nullptr, &immediatePool_), "vkCreateCommandPool");
    CheckVk(vkCreateFence(device_, &fence, nullptr, &immediateFence_), "vkCreateFence");
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    for (FrameContext& frame : frames_) {
        CheckVk(vkCreateCommandPool(device_, &pool, nullptr, &frame.pool), "vkCreateCommandPool");
        VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocate.commandPool = frame.pool;
        allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate.commandBufferCount = 1;
        CheckVk(vkAllocateCommandBuffers(device_, &allocate, &frame.cmd), "vkAllocateCommandBuffers");
        CheckVk(vkCreateFence(device_, &fence, nullptr, &frame.fence), "vkCreateFence");
        const VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        CheckVk(vkCreateSemaphore(device_, &semaphore, nullptr, &frame.acquired), "vkCreateSemaphore");
        frame.upload = CreateBuffer("frame upload ring", kUploadRing,
                                    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
        VkQueryPoolCreateInfo query{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        query.queryType = VK_QUERY_TYPE_TIMESTAMP;
        query.queryCount = kMaxTimestamps;
        CheckVk(vkCreateQueryPool(device_, &query, nullptr, &frame.queries), "vkCreateQueryPool");
        vkResetQueryPool(device_, frame.queries, 0, kMaxTimestamps);
    }
}

void Gpu::Shutdown() {
    if (!instance_) return;
    if (device_) {
        vkDeviceWaitIdle(device_);
        if (pipelineCache_) {
            size_t size = 0;
            if (vkGetPipelineCacheData(device_, pipelineCache_, &size, nullptr) == VK_SUCCESS && size > 0) {
                std::vector<char> data(size);
                if (vkGetPipelineCacheData(device_, pipelineCache_, &size, data.data()) == VK_SUCCESS) {
                    std::ofstream(cacheFile_, std::ios::binary | std::ios::trunc).write(data.data(), static_cast<std::streamsize>(size));
                }
            }
            vkDestroyPipelineCache(device_, pipelineCache_, nullptr);
        }
        DestroySwapchain();
        for (FrameContext& frame : frames_) {
            DestroyBuffer(frame.upload);
            DestroyBuffer(frame.readback);
            if (frame.queries) vkDestroyQueryPool(device_, frame.queries, nullptr);
            if (frame.acquired) vkDestroySemaphore(device_, frame.acquired, nullptr);
            if (frame.fence) vkDestroyFence(device_, frame.fence, nullptr);
            if (frame.pool) vkDestroyCommandPool(device_, frame.pool, nullptr);
        }
        if (immediateFence_) vkDestroyFence(device_, immediateFence_, nullptr);
        if (immediatePool_) vkDestroyCommandPool(device_, immediatePool_, nullptr);
        for (const VkSampler sampler : samplers_) {
            if (sampler) vkDestroySampler(device_, sampler, nullptr);
        }
        if (pipelineLayout_) vkDestroyPipelineLayout(device_, pipelineLayout_, nullptr);
        if (descriptorPool_) vkDestroyDescriptorPool(device_, descriptorPool_, nullptr);
        if (setLayout_) vkDestroyDescriptorSetLayout(device_, setLayout_, nullptr);
        for (const MemoryBlock& block : blocks_) vkFreeMemory(device_, block.memory, nullptr);
        vkDestroyDevice(device_, nullptr);
    }
    if (surface_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
    if (messenger_) vkDestroyDebugUtilsMessengerEXT(instance_, messenger_, nullptr);
    vkDestroyInstance(instance_, nullptr);
    instance_ = VK_NULL_HANDLE;
    device_ = VK_NULL_HANDLE;
}

// ---------------------------------------------------------------------------------------------------------------------
// Memory

GpuAllocation Gpu::AllocateMemory(const VkMemoryRequirements& requirements, VkMemoryPropertyFlags wanted, VkMemoryPropertyFlags preferred, bool linear) {
    // Memory types in the order of suitability. When a small dedicated heap is full, shared memory takes over.
    std::array<uint32_t, VK_MAX_MEMORY_TYPES> types{};
    size_t typeCount = 0;
    for (const VkMemoryPropertyFlags flags : {wanted | preferred, wanted, wanted & ~static_cast<VkMemoryPropertyFlags>(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)}) {
        for (uint32_t i = 0; i < memoryProperties_.memoryTypeCount; ++i) {
            const bool suitable = (requirements.memoryTypeBits & (1u << i)) != 0 && (memoryProperties_.memoryTypes[i].propertyFlags & flags) == flags;
            if (suitable && std::find(types.begin(), types.begin() + static_cast<std::ptrdiff_t>(typeCount), i) == types.begin() + static_cast<std::ptrdiff_t>(typeCount)) types[typeCount++] = i;
        }
    }
    const bool map = (wanted & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0;

    /// Returns no memory when the heap of this type is exhausted.
    const auto allocateBlock = [&](VkDeviceSize size, uint32_t type) {
        VkMemoryAllocateFlagsInfo flags{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
        flags.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
        VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        info.pNext = linear ? &flags : nullptr;
        info.allocationSize = size;
        info.memoryTypeIndex = type;
        VkDeviceMemory memory{};
        const VkResult code = vkAllocateMemory(device_, &info, nullptr, &memory);
        if (code == VK_ERROR_OUT_OF_DEVICE_MEMORY || code == VK_ERROR_OUT_OF_HOST_MEMORY) return VkDeviceMemory{};
        CheckVk(code, "vkAllocateMemory");
        allocatedBytes_ += size;
        return memory;
    };

    GpuAllocation result;
    result.size = requirements.size;
    result.linear = linear;
    for (size_t candidate = 0; candidate < typeCount; ++candidate) {
        const uint32_t type = types[candidate];
        result.type = type;
        if (requirements.size > kBlockSize / 3) {
            result.memory = allocateBlock(requirements.size, type);
            if (!result.memory) continue;
            if (map) CheckVk(vkMapMemory(device_, result.memory, 0, VK_WHOLE_SIZE, 0, &result.mapped), "vkMapMemory");
            return result;
        }
        if (TakeRange(result, requirements, map)) return result;
        MemoryBlock block;
        block.memory = allocateBlock(kBlockSize, type);
        if (!block.memory) continue;
        block.size = kBlockSize;
        block.type = type;
        block.linear = linear;
        block.free.push_back({0, kBlockSize});
        if (map) CheckVk(vkMapMemory(device_, block.memory, 0, VK_WHOLE_SIZE, 0, &block.mapped), "vkMapMemory");
        blocks_.push_back(std::move(block));
        if (TakeRange(result, requirements, map)) return result;
    }
    CheckVk(VK_ERROR_OUT_OF_DEVICE_MEMORY, "memory allocation");
    return result;
}

bool Gpu::TakeRange(GpuAllocation& result, const VkMemoryRequirements& requirements, bool map) {
    // First fit inside the shared blocks. Buffers and images never share a block.
    for (size_t b = 0; b < blocks_.size(); ++b) {
        MemoryBlock& block = blocks_[b];
        if (block.type != result.type || block.linear != result.linear || (map && !block.mapped)) continue;
        for (size_t r = 0; r < block.free.size(); ++r) {
            const MemoryBlock::Range range = block.free[r];
            const VkDeviceSize start = AlignUp(range.offset, requirements.alignment), end = start + requirements.size;
            if (end > range.offset + range.size) continue;
            block.free.erase(block.free.begin() + static_cast<std::ptrdiff_t>(r));
            if (start > range.offset) block.free.push_back({range.offset, start - range.offset});
            if (end < range.offset + range.size) block.free.push_back({end, range.offset + range.size - end});
            result.memory = block.memory;
            result.offset = start;
            result.block = static_cast<int32_t>(b);
            result.mapped = block.mapped ? static_cast<char*>(block.mapped) + start : nullptr;
            return true;
        }
    }
    return false;
}

void Gpu::FreeMemory(const GpuAllocation& a) {
    if (!a.memory) return;
    if (a.block < 0) {
        vkFreeMemory(device_, a.memory, nullptr);
        allocatedBytes_ -= a.size;
        return;
    }
    // Return the range and merge neighbors.
    auto& free = blocks_[static_cast<size_t>(a.block)].free;
    free.push_back({a.offset, a.size});
    std::sort(free.begin(), free.end(), [](const auto& x, const auto& y) { return x.offset < y.offset; });
    for (size_t i = 0; i + 1 < free.size();) {
        if (free[i].offset + free[i].size == free[i + 1].offset) {
            free[i].size += free[i + 1].size;
            free.erase(free.begin() + static_cast<std::ptrdiff_t>(i) + 1);
        } else {
            ++i;
        }
    }
}

void Gpu::Name(VkObjectType type, uint64_t handle, const char* name) const {
    if (!vkSetDebugUtilsObjectNameEXT || !messenger_) return;
    VkDebugUtilsObjectNameInfoEXT info{VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT};
    info.objectType = type;
    info.objectHandle = handle;
    info.pObjectName = name;
    vkSetDebugUtilsObjectNameEXT(device_, &info);
}

GpuBuffer Gpu::CreateBuffer(const char* name, VkDeviceSize size, VkBufferUsageFlags usage, bool hostVisible) {
    GpuBuffer buffer;
    buffer.size = std::max<VkDeviceSize>(size, 16);
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = buffer.size;
    info.usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    CheckVk(vkCreateBuffer(device_, &info, nullptr, &buffer.handle), "vkCreateBuffer");
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device_, buffer.handle, &requirements);
    buffer.memory = hostVisible ? AllocateMemory(requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                                 (usage & VK_BUFFER_USAGE_TRANSFER_DST_BIT) ? VK_MEMORY_PROPERTY_HOST_CACHED_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, true)
                                : AllocateMemory(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, true);
    CheckVk(vkBindBufferMemory(device_, buffer.handle, buffer.memory.memory, buffer.memory.offset), "vkBindBufferMemory");
    buffer.mapped = buffer.memory.mapped;
    VkBufferDeviceAddressInfo address{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    address.buffer = buffer.handle;
    buffer.address = vkGetBufferDeviceAddress(device_, &address);
    Name(VK_OBJECT_TYPE_BUFFER, reinterpret_cast<uint64_t>(buffer.handle), name);
    return buffer;
}

void Gpu::DestroyBuffer(GpuBuffer& buffer) {
    if (!buffer.handle) return;
    vkDestroyBuffer(device_, buffer.handle, nullptr);
    FreeMemory(buffer.memory);
    buffer = {};
}

GpuBuffer Gpu::CreateStaticBuffer(const char* name, const void* data, VkDeviceSize size, VkBufferUsageFlags usage) {
    GpuBuffer buffer = CreateBuffer(name, size, usage | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false);
    if (size == 0) return buffer;
    GpuBuffer staging = CreateBuffer("staging", size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
    std::memcpy(staging.mapped, data, size);
    Immediate([&](VkCommandBuffer cmd) {
        const VkBufferCopy copy{0, 0, size};
        vkCmdCopyBuffer(cmd, staging.handle, buffer.handle, 1, &copy);
        MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
    });
    DestroyBuffer(staging);
    return buffer;
}

// ---------------------------------------------------------------------------------------------------------------------
// Images

uint32_t Gpu::AllocateSlot(uint32_t binding) {
    if (nextSlot_[binding] >= kBindingSizes[binding]) CheckVk(VK_ERROR_OUT_OF_HOST_MEMORY, "descriptor slot allocation");
    return nextSlot_[binding]++;
}

void Gpu::WriteDescriptor(uint32_t binding, uint32_t index, VkDescriptorType type, VkImageView view, VkImageLayout layout) const {
    VkDescriptorImageInfo image{VK_NULL_HANDLE, view, layout};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = set_;
    write.dstBinding = binding;
    write.dstArrayElement = index;
    write.descriptorCount = 1;
    write.descriptorType = type;
    write.pImageInfo = &image;
    vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
}

void Gpu::RegisterImage(GpuImage& image, const GpuImage* reuse) {
    const ImageDesc& d = image.desc;
    if (d.usage & VK_IMAGE_USAGE_SAMPLED_BIT) {
        const uint32_t binding = d.cube ? kTextureCube : (d.samples != VK_SAMPLE_COUNT_1_BIT ? kTexture2DMS : (d.depth > 1 ? kTexture3D : (d.layers > 1 ? kTexture2DArray : kTexture2D)));
        image.sampled = reuse && reuse->sampled != UINT32_MAX ? reuse->sampled : AllocateSlot(binding);
        WriteDescriptor(binding, image.sampled, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, image.view, d.general ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    if (d.usage & VK_IMAGE_USAGE_STORAGE_BIT) {
        const uint32_t binding = d.depth > 1 ? kStorage3D : (d.layers > 1 ? kStorage2DArray : kStorage2D);
        image.storage.resize(d.mips);
        for (uint32_t m = 0; m < d.mips; ++m) {
            image.storage[m] = reuse && m < reuse->storage.size() ? reuse->storage[m] : AllocateSlot(binding);
            WriteDescriptor(binding, image.storage[m], VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, image.mipViews[m], VK_IMAGE_LAYOUT_GENERAL);
        }
        // Keep the surplus slots of a larger predecessor for later growth.
        if (reuse) {
            for (size_t m = d.mips; m < reuse->storage.size(); ++m) image.storage.push_back(reuse->storage[m]);
        }
    }
}

GpuImage Gpu::CreateImage(const ImageDesc& desc) {
    GpuImage image = MakeImage(desc);
    RegisterImage(image, nullptr);
    return image;
}

GpuImage Gpu::MakeImage(const ImageDesc& desc) {
    GpuImage image;
    image.desc = desc;
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    if (desc.cube) info.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    info.imageType = desc.depth > 1 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    info.format = desc.format;
    info.extent = {desc.width, desc.height, desc.depth};
    info.mipLevels = desc.mips;
    info.arrayLayers = desc.layers;
    info.samples = desc.samples;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = desc.usage;
    CheckVk(vkCreateImage(device_, &info, nullptr, &image.handle), "vkCreateImage");
    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_, image.handle, &requirements);
    image.memory = AllocateMemory(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, false);
    CheckVk(vkBindImageMemory(device_, image.handle, image.memory.memory, image.memory.offset), "vkBindImageMemory");
    Name(VK_OBJECT_TYPE_IMAGE, reinterpret_cast<uint64_t>(image.handle), desc.name);

    const auto view = [&](VkImageViewType type, uint32_t mip, uint32_t mipCount, uint32_t layer, uint32_t layerCount) {
        VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        v.image = image.handle;
        v.viewType = type;
        v.format = desc.format;
        v.subresourceRange = {AspectOf(desc.format), mip, mipCount, layer, layerCount};
        VkImageView result{};
        CheckVk(vkCreateImageView(device_, &v, nullptr, &result), "vkCreateImageView");
        return result;
    };
    const VkImageViewType full = desc.cube ? VK_IMAGE_VIEW_TYPE_CUBE : (desc.depth > 1 ? VK_IMAGE_VIEW_TYPE_3D : (desc.layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D));
    image.view = view(full, 0, desc.mips, 0, desc.layers);
    if (desc.mips > 1 || desc.cube || (desc.usage & VK_IMAGE_USAGE_STORAGE_BIT)) {
        const VkImageViewType slice = desc.cube ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : full;
        for (uint32_t m = 0; m < desc.mips; ++m) image.mipViews.push_back(view(slice, m, 1, 0, desc.layers));
    }
    if (desc.layers > 1) {
        for (uint32_t l = 0; l < desc.layers; ++l) image.layerViews.push_back(view(VK_IMAGE_VIEW_TYPE_2D, 0, 1, l, 1));
    }
    return image;
}

void Gpu::RecreateImage(GpuImage& image, const ImageDesc& desc) {
    GpuImage old = std::move(image);
    image = MakeImage(desc);
    RegisterImage(image, old.Valid() ? &old : nullptr);
    DestroyImage(old);
}

void Gpu::DestroyImage(GpuImage& image) {
    if (!image.handle) return;
    vkDestroyImageView(device_, image.view, nullptr);
    for (const VkImageView view : image.mipViews) vkDestroyImageView(device_, view, nullptr);
    for (const VkImageView view : image.layerViews) vkDestroyImageView(device_, view, nullptr);
    vkDestroyImage(device_, image.handle, nullptr);
    FreeMemory(image.memory);
    image = {};
}

void Gpu::UploadImage(GpuImage& image, const void* data, VkDeviceSize size, bool generateMips) {
    GpuBuffer staging = CreateBuffer("staging", size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
    std::memcpy(staging.mapped, data, size);
    Immediate([&](VkCommandBuffer cmd) {
        Transition(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {AspectOf(image.desc.format), 0, 0, image.desc.layers};
        copy.imageExtent = {image.desc.width, image.desc.height, image.desc.depth};
        vkCmdCopyBufferToImage(cmd, staging.handle, image.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        if (generateMips) GenerateMips(cmd, image);
        Transition(cmd, image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    });
    DestroyBuffer(staging);
}

void Gpu::Transition(VkCommandBuffer cmd, GpuImage& image, VkImageLayout layout, VkPipelineStageFlags2 stage, VkAccessFlags2 access, bool discard) {
    constexpr VkAccessFlags2 kWrites = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                       VK_ACCESS_2_TRANSFER_WRITE_BIT;
    const bool writes = ((image.access | access) & kWrites) != 0;
    if (image.layout == layout && !writes && (image.stage & stage) == stage) return;
    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = image.stage;
    barrier.srcAccessMask = image.access & kWrites;
    barrier.dstStageMask = stage;
    barrier.dstAccessMask = access;
    barrier.oldLayout = discard ? VK_IMAGE_LAYOUT_UNDEFINED : image.layout;
    barrier.newLayout = layout;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image.handle;
    barrier.subresourceRange = {AspectOf(image.desc.format), 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
    VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    info.imageMemoryBarrierCount = 1;
    info.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &info);
    image.layout = layout;
    image.stage = stage;
    image.access = access;
}

void Gpu::MemoryBarrier(VkCommandBuffer cmd, VkPipelineStageFlags2 fromStage, VkAccessFlags2 fromAccess, VkPipelineStageFlags2 toStage, VkAccessFlags2 toAccess) {
    VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    barrier.srcStageMask = fromStage;
    barrier.srcAccessMask = fromAccess;
    barrier.dstStageMask = toStage;
    barrier.dstAccessMask = toAccess;
    VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    info.memoryBarrierCount = 1;
    info.pMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &info);
}

void Gpu::GenerateMips(VkCommandBuffer cmd, GpuImage& image) const {
    const ImageDesc& d = image.desc;
    Transition(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    const auto barrier = [&](uint32_t mip, VkImageLayout from, VkImageLayout to, VkAccessFlags2 source, VkAccessFlags2 target) {
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        b.srcAccessMask = source;
        b.dstAccessMask = target;
        b.oldLayout = from;
        b.newLayout = to;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image.handle;
        b.subresourceRange = {AspectOf(d.format), mip, 1, 0, VK_REMAINING_ARRAY_LAYERS};
        VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        info.imageMemoryBarrierCount = 1;
        info.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cmd, &info);
    };
    const auto extent = [](uint32_t v, uint32_t mip) { return static_cast<int32_t>(std::max(v >> mip, 1u)); };
    for (uint32_t m = 1; m < d.mips; ++m) {
        barrier(m - 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        VkImageBlit blit{};
        blit.srcSubresource = {AspectOf(d.format), m - 1, 0, d.layers};
        blit.srcOffsets[1] = {extent(d.width, m - 1), extent(d.height, m - 1), extent(d.depth, m - 1)};
        blit.dstSubresource = {AspectOf(d.format), m, 0, d.layers};
        blit.dstOffsets[1] = {extent(d.width, m), extent(d.height, m), extent(d.depth, m)};
        vkCmdBlitImage(cmd, image.handle, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
    }
    if (d.mips > 1) barrier(d.mips - 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    if (d.mips > 1) image.layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    image.stage = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    image.access = VK_ACCESS_2_TRANSFER_WRITE_BIT;
}

void Gpu::Immediate(const std::function<void(VkCommandBuffer)>& record) {
    vkResetCommandPool(device_, immediatePool_, 0);
    VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    allocate.commandPool = immediatePool_;
    allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate.commandBufferCount = 1;
    VkCommandBuffer cmd{};
    CheckVk(vkAllocateCommandBuffers(device_, &allocate, &cmd), "vkAllocateCommandBuffers");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    CheckVk(vkBeginCommandBuffer(cmd, &begin), "vkBeginCommandBuffer");
    record(cmd);
    CheckVk(vkEndCommandBuffer(cmd), "vkEndCommandBuffer");
    VkCommandBufferSubmitInfo commands{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    commands.commandBuffer = cmd;
    VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &commands;
    CheckVk(vkResetFences(device_, 1, &immediateFence_), "vkResetFences");
    CheckVk(vkQueueSubmit2(graphicsQueue_, 1, &submit, immediateFence_), "vkQueueSubmit2");
    CheckVk(vkWaitForFences(device_, 1, &immediateFence_, VK_TRUE, UINT64_MAX), "vkWaitForFences");
}

// ---------------------------------------------------------------------------------------------------------------------
// Pipelines

VkShaderModule Gpu::LoadShader(const char* name) {
    const std::string path = std::format("{}/{}.spv", shaderDirectory_, name);
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        const std::string message = std::format("Shader file is missing: {}. Run build.bat to compile the shaders.", path);
        LogError("{}", message);
        throw std::runtime_error(message);
    }
    std::vector<uint32_t> code(static_cast<size_t>(file.tellg()) / 4);
    file.seekg(0);
    file.read(reinterpret_cast<char*>(code.data()), static_cast<std::streamsize>(code.size() * 4));
    VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize = code.size() * 4;
    info.pCode = code.data();
    VkShaderModule module{};
    CheckVk(vkCreateShaderModule(device_, &info, nullptr, &module), "vkCreateShaderModule");
    return module;
}

VkPipeline Gpu::CreateGraphicsPipeline(const GraphicsPipelineDesc& d) {
    std::vector<VkSpecializationMapEntry> entries;
    for (uint32_t i = 0; i < d.constants.size(); ++i) entries.push_back({i, i * 4, 4});
    const VkSpecializationInfo specialization{static_cast<uint32_t>(entries.size()), entries.data(), d.constants.size() * 4, d.constants.data()};
    std::vector<VkPipelineShaderStageCreateInfo> stages;
    for (const auto& [file, stage] : {std::pair{d.vertex, VK_SHADER_STAGE_VERTEX_BIT}, std::pair{d.fragment, VK_SHADER_STAGE_FRAGMENT_BIT}}) {
        if (!file) continue;
        VkPipelineShaderStageCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        info.stage = stage;
        info.module = LoadShader(file);
        info.pName = "main";
        info.pSpecializationInfo = d.constants.empty() ? nullptr : &specialization;
        stages.push_back(info);
    }
    const VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = d.topology;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = d.cull;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    raster.depthBiasEnable = d.depthBias ? VK_TRUE : VK_FALSE;
    raster.depthClampEnable = d.depthClamp ? VK_TRUE : VK_FALSE;
    VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = d.samples;
    multisample.alphaToCoverageEnable = d.alphaToCoverage && d.samples != VK_SAMPLE_COUNT_1_BIT ? VK_TRUE : VK_FALSE;
    multisample.sampleShadingEnable = d.sampleShading ? VK_TRUE : VK_FALSE;
    multisample.minSampleShading = 1.0f;
    VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depth.depthTestEnable = d.depth != VK_FORMAT_UNDEFINED && d.depthTest ? VK_TRUE : VK_FALSE;
    depth.depthWriteEnable = d.depth != VK_FORMAT_UNDEFINED && d.depthWrite ? VK_TRUE : VK_FALSE;
    depth.depthCompareOp = d.compare;
    std::vector<VkPipelineColorBlendAttachmentState> attachments(d.colors.size());
    for (auto& a : attachments) {
        a.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        a.blendEnable = d.blend != Blend::None ? VK_TRUE : VK_FALSE;
        a.srcColorBlendFactor = d.blend == Blend::Alpha ? VK_BLEND_FACTOR_SRC_ALPHA : VK_BLEND_FACTOR_ONE;
        a.dstColorBlendFactor = d.blend == Blend::Additive ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        a.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        a.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        a.colorBlendOp = a.alphaBlendOp = VK_BLEND_OP_ADD;
    }
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = static_cast<uint32_t>(attachments.size());
    blend.pAttachments = attachments.data();
    std::vector<VkDynamicState> dynamic{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    if (d.depthBias) dynamic.push_back(VK_DYNAMIC_STATE_DEPTH_BIAS);
    VkPipelineDynamicStateCreateInfo dynamicInfo{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamicInfo.dynamicStateCount = static_cast<uint32_t>(dynamic.size());
    dynamicInfo.pDynamicStates = dynamic.data();
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = static_cast<uint32_t>(d.colors.size());
    rendering.pColorAttachmentFormats = d.colors.data();
    rendering.depthAttachmentFormat = d.depth;
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.pNext = &rendering;
    info.stageCount = static_cast<uint32_t>(stages.size());
    info.pStages = stages.data();
    info.pVertexInputState = &vertex;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamicInfo;
    info.layout = pipelineLayout_;
    VkPipeline pipeline{};
    CheckVk(vkCreateGraphicsPipelines(device_, pipelineCache_, 1, &info, nullptr, &pipeline), d.name);
    Name(VK_OBJECT_TYPE_PIPELINE, reinterpret_cast<uint64_t>(pipeline), d.name);
    for (const auto& stage : stages) vkDestroyShaderModule(device_, stage.module, nullptr);
    return pipeline;
}

VkPipeline Gpu::CreateComputePipeline(const char* shader, const std::vector<uint32_t>& constants) {
    std::vector<VkSpecializationMapEntry> entries;
    for (uint32_t i = 0; i < constants.size(); ++i) entries.push_back({i, i * 4, 4});
    const VkSpecializationInfo specialization{static_cast<uint32_t>(entries.size()), entries.data(), constants.size() * 4, constants.data()};
    VkComputePipelineCreateInfo info{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    info.stage.module = LoadShader(shader);
    info.stage.pName = "main";
    info.stage.pSpecializationInfo = constants.empty() ? nullptr : &specialization;
    info.layout = pipelineLayout_;
    VkPipeline pipeline{};
    CheckVk(vkCreateComputePipelines(device_, pipelineCache_, 1, &info, nullptr, &pipeline), shader);
    Name(VK_OBJECT_TYPE_PIPELINE, reinterpret_cast<uint64_t>(pipeline), shader);
    vkDestroyShaderModule(device_, info.stage.module, nullptr);
    return pipeline;
}

void Gpu::BindGlobals(VkCommandBuffer cmd) const {
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_, 0, 1, &set_, 0, nullptr);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipelineLayout_, 0, 1, &set_, 0, nullptr);
}

void Gpu::Push(VkCommandBuffer cmd, const void* data, uint32_t size) const {
    vkCmdPushConstants(cmd, pipelineLayout_, VK_SHADER_STAGE_ALL, 0, size, data);
}

VkSampleCountFlagBits Gpu::MaxSamples(VkSampleCountFlagBits wanted) const {
    const VkSampleCountFlags available = properties_.limits.framebufferColorSampleCounts & properties_.limits.framebufferDepthSampleCounts;
    for (int bit = static_cast<int>(wanted); bit > 1; bit >>= 1) {
        if (available & static_cast<VkSampleCountFlags>(bit)) return static_cast<VkSampleCountFlagBits>(bit);
    }
    return VK_SAMPLE_COUNT_1_BIT;
}

// ---------------------------------------------------------------------------------------------------------------------
// Swapchain and frames

bool Gpu::CreateSwapchain() {
    VkSurfaceCapabilitiesKHR capabilities{};
    CheckVk(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_, surface_, &capabilities), "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    const VkExtent2D extent = capabilities.currentExtent;
    if (extent.width == 0 || extent.height == 0 || extent.width == UINT32_MAX) return false;

    uint32_t count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &count, formats.data());
    VkSurfaceFormatKHR chosen = formats.at(0);
    for (const VkSurfaceFormatKHR& format : formats) {
        if (format.format == VK_FORMAT_B8G8R8A8_UNORM && format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) chosen = format;
    }
    vkGetPhysicalDeviceSurfacePresentModesKHR(physical_, surface_, &count, nullptr);
    std::vector<VkPresentModeKHR> modes(count);
    vkGetPhysicalDeviceSurfacePresentModesKHR(physical_, surface_, &count, modes.data());
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    if (!vsync_) {
        for (const VkPresentModeKHR wanted : {VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR}) {
            if (std::find(modes.begin(), modes.end(), wanted) != modes.end()) mode = wanted;
        }
    }

    VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    info.surface = surface_;
    info.minImageCount = std::max(capabilities.minImageCount, 3u);
    if (capabilities.maxImageCount) info.minImageCount = std::min(info.minImageCount, capabilities.maxImageCount);
    info.imageFormat = chosen.format;
    info.imageColorSpace = chosen.colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    swapReadable_ = (capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (swapReadable_) info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    const uint32_t families[] = {graphicsFamily_, presentFamily_};
    if (graphicsFamily_ != presentFamily_) {
        info.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        info.queueFamilyIndexCount = 2;
        info.pQueueFamilyIndices = families;
    }
    info.preTransform = capabilities.currentTransform;
    info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    info.presentMode = mode;
    info.clipped = VK_TRUE;
    info.oldSwapchain = swapchain_;
    VkSwapchainKHR created{};
    const VkResult result = vkCreateSwapchainKHR(device_, &info, nullptr, &created);
    if (result != VK_SUCCESS) {
        LogWarning("The swapchain could not be created: {}.", VulkanResultName(result));
        return false;
    }
    DestroySwapchain();
    swapchain_ = created;
    vkGetSwapchainImagesKHR(device_, swapchain_, &count, nullptr);
    swapImages_.resize(count);
    vkGetSwapchainImagesKHR(device_, swapchain_, &count, swapImages_.data());
    for (const VkImage image : swapImages_) {
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = chosen.format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkImageView handle{};
        CheckVk(vkCreateImageView(device_, &view, nullptr, &handle), "vkCreateImageView");
        swapViews_.push_back(handle);
        const VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkSemaphore finished{};
        CheckVk(vkCreateSemaphore(device_, &semaphore, nullptr, &finished), "vkCreateSemaphore");
        renderFinished_.push_back(finished);
    }
    if (extent.width != swapchainInfo_.width || extent.height != swapchainInfo_.height) resized_ = true;
    swapchainInfo_ = {extent.width, extent.height, chosen.format, mode, count};
    swapchainDirty_ = false;
    LogInfo("Swapchain {} x {}, {} images, present mode {}", extent.width, extent.height, count,
            mode == VK_PRESENT_MODE_FIFO_KHR ? "FIFO" : (mode == VK_PRESENT_MODE_MAILBOX_KHR ? "MAILBOX" : "IMMEDIATE"));
    return true;
}

void Gpu::DestroySwapchain() {
    for (const VkImageView view : swapViews_) vkDestroyImageView(device_, view, nullptr);
    for (const VkSemaphore semaphore : renderFinished_) vkDestroySemaphore(device_, semaphore, nullptr);
    swapViews_.clear();
    renderFinished_.clear();
    swapImages_.clear();
    if (swapchain_) vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
}

void Gpu::SetVsync(bool vsync) {
    if (vsync_ == vsync) return;
    vsync_ = vsync;
    swapchainDirty_ = true;
}

bool Gpu::ConsumeResized() { return std::exchange(resized_, false); }

bool Gpu::BeginFrame(Frame& out) {
    FrameContext& frame = frames_[frameIndex_];
    {
        const WaitTimer timer(waitMs_);
        CheckVk(vkWaitForFences(device_, 1, &frame.fence, VK_TRUE, UINT64_MAX), "vkWaitForFences");
    }

    // Results of the previous use of this slot
    if (frame.queryCount > 1) {
        std::array<uint64_t, kMaxTimestamps> stamps{};
        if (vkGetQueryPoolResults(device_, frame.queries, 0, frame.queryCount, sizeof(stamps), stamps.data(), sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
            const double scale = static_cast<double>(properties_.limits.timestampPeriod) * 1e-6;
            timings_.clear();
            for (uint32_t i = 0; i + 1 < frame.queryCount; i += 2) {
                timings_.push_back({frame.timingNames[i / 2], static_cast<double>(stamps[i + 1] - stamps[i]) * scale});
            }
            gpuFrameMs_ = static_cast<double>(stamps[frame.queryCount - 1] - stamps[0]) * scale;
        }
    }
    if (frame.readbackPending) {
        frame.readbackPending = false;
        captureWidth_ = frame.readbackWidth;
        captureHeight_ = frame.readbackHeight;
        const size_t bytes = static_cast<size_t>(captureWidth_) * captureHeight_ * 4;
        capture_.resize(bytes);
        std::memcpy(capture_.data(), frame.readback.mapped, bytes);
    }

    if (swapchainDirty_ || !swapchain_) {
        vkDeviceWaitIdle(device_);
        if (!CreateSwapchain()) return false;
    }
    uint32_t image = 0;
    VkResult result;
    {
        const WaitTimer timer(waitMs_);
        result = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, frame.acquired, VK_NULL_HANDLE, &image);
    }
    if (result == VK_ERROR_OUT_OF_DATE_KHR) {
        vkDeviceWaitIdle(device_);
        if (!CreateSwapchain()) return false;
        result = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, frame.acquired, VK_NULL_HANDLE, &image);
    }
    if (result == VK_SUBOPTIMAL_KHR) swapchainDirty_ = true;
    else if (result != VK_SUCCESS) {
        if (result != VK_ERROR_OUT_OF_DATE_KHR) CheckVk(result, "vkAcquireNextImageKHR");
        swapchainDirty_ = true;
        return false;
    }

    CheckVk(vkResetFences(device_, 1, &frame.fence), "vkResetFences");
    CheckVk(vkResetCommandPool(device_, frame.pool, 0), "vkResetCommandPool");
    vkResetQueryPool(device_, frame.queries, 0, kMaxTimestamps);
    frame.queryCount = 0;
    frame.timingNames.clear();
    frame.uploadHead = 0;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    CheckVk(vkBeginCommandBuffer(frame.cmd, &begin), "vkBeginCommandBuffer");
    BindGlobals(frame.cmd);

    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT;
    barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = swapImages_[image];
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    info.imageMemoryBarrierCount = 1;
    info.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(frame.cmd, &info);

    out = {frame.cmd, frameIndex_, image, swapImages_[image], swapViews_[image]};
    return true;
}

Gpu::Upload Gpu::Allocate(VkDeviceSize size, VkDeviceSize alignment) {
    FrameContext& frame = frames_[frameIndex_];
    const VkDeviceSize start = AlignUp(frame.uploadHead, alignment);
    if (start + size > frame.upload.size) CheckVk(VK_ERROR_OUT_OF_HOST_MEMORY, "frame upload ring");
    frame.uploadHead = start + size;
    return {static_cast<char*>(frame.upload.mapped) + start, frame.upload.address + start, frame.upload.handle, start};
}

void Gpu::BeginTiming(VkCommandBuffer cmd, const char* name) {
    FrameContext& frame = frames_[frameIndex_];
    if (frame.queryCount + 2 > kMaxTimestamps) return;
    frame.timingNames.push_back(name);
    vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, frame.queries, frame.queryCount++);
}

void Gpu::EndTiming(VkCommandBuffer cmd) {
    FrameContext& frame = frames_[frameIndex_];
    if (frame.queryCount % 2 == 1) vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, frame.queries, frame.queryCount++);
}

void Gpu::EndFrame(Frame& current) {
    FrameContext& frame = frames_[frameIndex_];
    const auto transition = [&](VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 fromStage, VkAccessFlags2 fromAccess, VkPipelineStageFlags2 toStage, VkAccessFlags2 toAccess) {
        VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        barrier.srcStageMask = fromStage;
        barrier.srcAccessMask = fromAccess;
        barrier.dstStageMask = toStage;
        barrier.dstAccessMask = toAccess;
        barrier.oldLayout = from;
        barrier.newLayout = to;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = current.target;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        info.imageMemoryBarrierCount = 1;
        info.pImageMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(frame.cmd, &info);
    };
    VkImageLayout layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkPipelineStageFlags2 stage = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkAccessFlags2 access = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    if (readbackRequested_ && swapReadable_) {
        readbackRequested_ = false;
        const VkDeviceSize bytes = static_cast<VkDeviceSize>(swapchainInfo_.width) * swapchainInfo_.height * 4;
        if (frame.readback.size < bytes) {
            DestroyBuffer(frame.readback);
            frame.readback = CreateBuffer("readback", bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
        }
        transition(layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, stage, access, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {swapchainInfo_.width, swapchainInfo_.height, 1};
        vkCmdCopyImageToBuffer(frame.cmd, current.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, frame.readback.handle, 1, &copy);
        MemoryBarrier(frame.cmd, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
        frame.readbackPending = true;
        frame.readbackWidth = swapchainInfo_.width;
        frame.readbackHeight = swapchainInfo_.height;
        layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        stage = VK_PIPELINE_STAGE_2_COPY_BIT;
        access = 0;
    }
    transition(layout, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, stage, access, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0);
    CheckVk(vkEndCommandBuffer(frame.cmd), "vkEndCommandBuffer");

    VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    wait.semaphore = frame.acquired;
    wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSemaphoreSubmitInfo signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    signal.semaphore = renderFinished_[current.swapImage];
    signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkCommandBufferSubmitInfo commands{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    commands.commandBuffer = frame.cmd;
    VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    submit.waitSemaphoreInfoCount = 1;
    submit.pWaitSemaphoreInfos = &wait;
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &commands;
    submit.signalSemaphoreInfoCount = 1;
    submit.pSignalSemaphoreInfos = &signal;
    CheckVk(vkQueueSubmit2(graphicsQueue_, 1, &submit, frame.fence), "vkQueueSubmit2");

    VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &renderFinished_[current.swapImage];
    present.swapchainCount = 1;
    present.pSwapchains = &swapchain_;
    present.pImageIndices = &current.swapImage;
    VkResult result;
    {
        const WaitTimer timer(waitMs_);
        result = vkQueuePresentKHR(presentQueue_, &present);
    }
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) swapchainDirty_ = true;
    else CheckVk(result, "vkQueuePresentKHR");
    frameIndex_ = (frameIndex_ + 1) % kFramesInFlight;
}

bool Gpu::FetchReadback(std::vector<uint8_t>& bgra, uint32_t& width, uint32_t& height) {
    if (capture_.empty()) return false;
    bgra = std::move(capture_);
    capture_.clear();
    width = captureWidth_;
    height = captureHeight_;
    return true;
}

}  // namespace bw
