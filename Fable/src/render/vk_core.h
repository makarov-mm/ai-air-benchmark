// BREAKWATER - Vulkan foundation: instance, device, swapchain, memory, images, buffers, pipelines.
// Uses the official Vulkan C API only. Resource lifetimes and memory are managed here by hand.
#pragma once

#include <vulkan/vulkan_core.h>

#include <string>
#include <vector>

namespace bw {

struct GpuImage {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t width = 0, height = 0, depth = 1, layers = 1, mips = 1;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED; // layout of the whole image as tracked by the renderer
    std::vector<VkImageView> subViews;                // extra views (per layer, per mip, per face)
};

struct GpuBuffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
    void* mapped = nullptr;
};

struct ImageDesc {
    uint32_t width = 1, height = 1, depth = 1, layers = 1, mips = 1;
    VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
    VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    bool cube = false;
    bool arrayView = false; // create the default view as an array view even for one layer
};

enum class BlendMode { Opaque, Alpha, Premultiplied, Additive, Multiply };

struct PipelineDesc {
    VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    std::vector<VkVertexInputBindingDescription> bindings;
    std::vector<VkVertexInputAttributeDescription> attributes;
    std::vector<VkFormat> colorFormats;
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    VkCullModeFlags cull = VK_CULL_MODE_BACK_BIT;
    bool depthTest = true, depthWrite = true;
    VkCompareOp depthCompare = VK_COMPARE_OP_GREATER_OR_EQUAL; // reversed Z
    BlendMode blend = BlendMode::Opaque;
    bool depthBias = false;
    float depthBiasConstant = 0.0f, depthBiasSlope = 0.0f;
    bool depthClamp = false;
    VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    bool alphaToCoverage = false;
    uint32_t colorWriteMask = 0xF;
};

class Gpu {
public:
    bool init(void* moduleHandle, void* windowHandle, bool wantValidation);
    void shutdown();

    bool createSwapchain(uint32_t width, uint32_t height, bool vsync);
    void destroySwapchain();

    bool createImage(const ImageDesc& desc, GpuImage& out);
    void destroyImage(GpuImage& img);
    VkImageView createView(const GpuImage& img, VkImageViewType type, uint32_t baseMip, uint32_t mipCount, uint32_t baseLayer, uint32_t layerCount);
    bool createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, bool hostVisible, GpuBuffer& out);
    void destroyBuffer(GpuBuffer& buf);

    VkCommandBuffer beginOneTime();
    void endOneTime(VkCommandBuffer cmd);
    bool uploadBuffer(GpuBuffer& dst, const void* data, size_t bytes);
    // Uploads tightly packed pixel data for mip 0 of all layers (or all depth slices) and optionally builds the mip chain.
    bool uploadImage(GpuImage& img, const void* pixels, size_t bytes, bool generateMips);
    void transition(VkCommandBuffer cmd, GpuImage& img, VkImageLayout newLayout);
    void barrier(VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect, VkImageLayout oldLayout, VkImageLayout newLayout,
                 uint32_t baseMip, uint32_t mipCount, uint32_t baseLayer, uint32_t layerCount);

    VkShaderModule loadShader(const std::string& path);
    VkSampler createSampler(VkFilter filter, VkSamplerAddressMode address, bool anisotropic, bool compare, float maxLod);
    VkPipeline createPipeline(const PipelineDesc& desc);
    VkDescriptorSetLayout createSetLayout(const std::vector<VkDescriptorSetLayoutBinding>& bindings);
    VkPipelineLayout createPipelineLayout(const std::vector<VkDescriptorSetLayout>& sets, uint32_t pushConstantBytes, VkShaderStageFlags pushStages);
    VkDescriptorSet allocateSet(VkDescriptorSetLayout layout);

    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queueFamily = 0;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkFormat swapFormat = VK_FORMAT_UNDEFINED;
    VkExtent2D swapExtent{0, 0};
    std::vector<VkImage> swapImages;
    std::vector<VkImageView> swapViews;
    // One semaphore per swapchain image, signaled when rendering to that image has finished and waited on
    // by its presentation. (A semaphore per frame slot could be signaled again while the presentation
    // engine still holds it.)
    std::vector<VkSemaphore> swapPresentReady;
    VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
    bool swapCanReadBack = false;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties properties{};
    VkPhysicalDeviceMemoryProperties memoryProperties{};
    VkSampleCountFlagBits msaaSamples = VK_SAMPLE_COUNT_1_BIT;
    VkResolveModeFlagBits depthResolveMode = VK_RESOLVE_MODE_NONE;
    bool anisotropy = false;
    bool depthClamp = false;
    bool validationEnabled = false;      // the Khronos validation layer was enabled by this process
    bool validationMessenger = false;    // a debug messenger collects validation messages
    uint32_t validationErrors = 0, validationWarnings = 0;
    std::string deviceName;
    std::string apiVersionText, driverVersionText;

    std::vector<VkShaderModule> shaderModules;
    std::vector<VkSampler> samplers;
    std::vector<VkPipeline> pipelines;
    std::vector<VkPipelineLayout> pipelineLayouts;
    std::vector<VkDescriptorSetLayout> setLayouts;

private:
    uint32_t findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags flags) const;
    void* m_debugMessenger = nullptr;
};

const char* vkResultText(VkResult r);
const char* presentModeText(VkPresentModeKHR mode);

} // namespace bw
