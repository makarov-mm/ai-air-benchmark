#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <vulkan/vulkan.h>

#include <string>
#include <vector>
#include <array>
#include <cstdint>

namespace bw {

const char* VkResultToEnglishString(VkResult res);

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
    uint32_t arrayLayers = 1;
};

class VulkanContext {
public:
    static constexpr uint32_t kFramesInFlight = 2;

    VulkanContext() = default;
    ~VulkanContext();

    bool Initialize(HWND hwnd, uint32_t clientWidth, uint32_t clientHeight, bool preferUncappedPresent, std::string& outError);
    void Shutdown();

    bool RecreateSwapchain(uint32_t clientWidth, uint32_t clientHeight, std::string& outError);

    // Frame synchronization (returns false if swapchain is out-of-date or minimized and needs recreation)
    bool BeginFrame(uint32_t& outImageIndex, VkCommandBuffer& outCmd, float& outLastGpuFrameMs);
    bool EndFrameAndPresent(uint32_t imageIndex, VkCommandBuffer cmd, bool& outNeedsRecreate);

    // Memory & resource helpers
    uint32_t FindMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags properties) const;

    bool CreateBuffer(
        VkDeviceSize size,
        VkBufferUsageFlags usage,
        VkMemoryPropertyFlags properties,
        GpuBuffer& outBuf,
        bool mapPersistent = false);
    void DestroyBuffer(GpuBuffer& buf);
    bool UploadStaticBuffer(const void* data, VkDeviceSize size, VkBufferUsageFlags usage, GpuBuffer& outBuf);

    bool CreateImage(
        uint32_t width,
        uint32_t height,
        uint32_t mipLevels,
        uint32_t arrayLayers,
        VkImageCreateFlags flags,
        VkFormat format,
        VkImageUsageFlags usage,
        VkImageAspectFlags viewAspect,
        VkImageViewType viewType,
        GpuImage& outImg);
    void DestroyImage(GpuImage& img);

    bool UploadTexture2DWithMipmaps(
        const uint8_t* rgbaPixels,
        uint32_t width,
        uint32_t height,
        VkFormat format,
        GpuImage& outImg);

    VkCommandBuffer BeginOneTimeCommands();
    void EndOneTimeCommands(VkCommandBuffer cmd);

    void CmdTransitionImage(
        VkCommandBuffer cmd,
        VkImage image,
        VkImageAspectFlags aspect,
        VkImageLayout oldLayout,
        VkImageLayout newLayout,
        VkAccessFlags srcAccess,
        VkAccessFlags dstAccess,
        VkPipelineStageFlags srcStage,
        VkPipelineStageFlags dstStage,
        uint32_t baseMip = 0,
        uint32_t levelCount = 1,
        uint32_t baseLayer = 0,
        uint32_t layerCount = 1);

    VkShaderModule LoadShaderModuleFromFile(const std::string& spvPath) const;

    // Synchronous frame capture helper ONLY used during explicit --captures or screenshot request (never in normal play!)
    bool ReadbackSwapchainImage(uint32_t imageIndex, std::vector<uint8_t>& outPixels, bool& outIsBgra);

    // Getters
    VkInstance GetInstance() const { return m_instance; }
    VkPhysicalDevice GetPhysicalDevice() const { return m_physicalDevice; }
    VkDevice GetDevice() const { return m_device; }
    VkQueue GetGraphicsQueue() const { return m_graphicsQueue; }
    uint32_t GetGraphicsQueueFamily() const { return m_graphicsQueueFamily; }
    VkSwapchainKHR GetSwapchain() const { return m_swapchain; }
    VkFormat GetSwapchainFormat() const { return m_swapchainFormat; }
    bool IsSwapchainSrgb() const { return m_swapchainIsSrgb; }
    VkExtent2D GetSwapchainExtent() const { return m_swapchainExtent; }
    const std::vector<VkImage>& GetSwapchainImages() const { return m_swapchainImages; }
    const std::vector<VkImageView>& GetSwapchainImageViews() const { return m_swapchainImageViews; }
    uint32_t GetCurrentFrameIndex() const { return m_currentFrame; }
    const std::string& GetGpuName() const { return m_gpuName; }
    const char* GetPresentModeName() const;
    bool SupportsGpuTimestamps() const { return m_supportsTimestamps; }
    bool ValidationLayersActive() const { return m_validationEnabled; }
    uint64_t GetValidationErrorCount() const { return m_validationErrorCount; }

private:
    bool CreateSwapchainInternal(uint32_t width, uint32_t height, std::string& outError);
    void CleanupSwapchain();

    static VKAPI_ATTR VkBool32 VKAPI_CALL DebugCallback(
        VkDebugUtilsMessageSeverityFlagBitsEXT severity,
        VkDebugUtilsMessageTypeFlagsEXT type,
        const VkDebugUtilsMessengerCallbackDataEXT* callbackData,
        void* userData);

    VkInstance m_instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT m_debugMessenger = VK_NULL_HANDLE;
    VkSurfaceKHR m_surface = VK_NULL_HANDLE;
    VkPhysicalDevice m_physicalDevice = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties m_gpuProps{};
    VkPhysicalDeviceMemoryProperties m_memProps{};
    std::string m_gpuName = "Unknown GPU";

    VkDevice m_device = VK_NULL_HANDLE;
    uint32_t m_graphicsQueueFamily = 0;
    uint32_t m_presentQueueFamily = 0;
    VkQueue m_graphicsQueue = VK_NULL_HANDLE;
    VkQueue m_presentQueue = VK_NULL_HANDLE;

    bool m_preferUncappedPresent = false;
    bool m_validationEnabled = false;
    uint64_t m_validationErrorCount = 0;
    bool m_supportsTimestamps = false;
    float m_timestampPeriodNs = 1.0f;

    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    VkFormat m_swapchainFormat = VK_FORMAT_B8G8R8A8_SRGB;
    bool m_swapchainIsSrgb = true;
    VkPresentModeKHR m_presentMode = VK_PRESENT_MODE_FIFO_KHR;
    VkExtent2D m_swapchainExtent{1920, 1080};
    std::vector<VkImage> m_swapchainImages;
    std::vector<VkImageView> m_swapchainImageViews;

    VkCommandPool m_uploadCmdPool = VK_NULL_HANDLE;
    std::array<VkCommandPool, kFramesInFlight> m_frameCmdPools{};
    std::array<VkCommandBuffer, kFramesInFlight> m_frameCmdBuffers{};
    std::array<VkSemaphore, kFramesInFlight> m_imageAvailableSemaphores{};
    std::vector<VkSemaphore> m_renderFinishedSemaphores; // Indexed by swapchain image index!
    std::array<VkFence, kFramesInFlight> m_inFlightFences{};
    std::array<VkQueryPool, kFramesInFlight> m_timestampPools{};
    std::array<bool, kFramesInFlight> m_timestampValid{};
    uint32_t m_currentFrame = 0;
};

} // namespace bw
