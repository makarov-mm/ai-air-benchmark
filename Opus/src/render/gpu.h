// Vulkan 1.3 device layer: memory, resources, bindless descriptors, pipelines, swapchain and frame pacing.
#pragma once

#include <array>
#include <functional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/math.h"
#include "render/vulkan_api.h"

namespace bw {

/// Stops with a logged English message when a Vulkan call fails.
void CheckVk(VkResult result, const char* what);

struct GpuAllocation {
    VkDeviceMemory memory{};
    VkDeviceSize offset{}, size{};
    void* mapped{};
    uint32_t type{};
    int32_t block{-1};          ///< Index of the shared block, or -1 for a dedicated allocation.
    bool linear{};
};

struct GpuBuffer {
    VkBuffer handle{};
    VkDeviceSize size{};
    VkDeviceAddress address{};
    void* mapped{};
    GpuAllocation memory;
    template <class T> T* As() const { return static_cast<T*>(mapped); }
};

struct ImageDesc {
    const char* name{"image"};
    VkFormat format{VK_FORMAT_R8G8B8A8_UNORM};
    uint32_t width{1}, height{1}, depth{1};
    uint32_t mips{1}, layers{1};
    VkSampleCountFlagBits samples{VK_SAMPLE_COUNT_1_BIT};
    VkImageUsageFlags usage{VK_IMAGE_USAGE_SAMPLED_BIT};
    bool cube{};
    bool general{};                          ///< Sampled in the general layout, for images that are read and written in turn
};

struct GpuImage {
    VkImage handle{};
    VkImageView view{};                      ///< All mips and layers
    std::vector<VkImageView> mipViews;       ///< One view per mip covering all layers
    std::vector<VkImageView> layerViews;     ///< One 2D view per layer (mip 0), only for arrays and cubes
    ImageDesc desc;
    GpuAllocation memory;
    VkImageLayout layout{VK_IMAGE_LAYOUT_UNDEFINED};
    VkPipelineStageFlags2 stage{VK_PIPELINE_STAGE_2_NONE};
    VkAccessFlags2 access{};
    uint32_t sampled{UINT32_MAX};            ///< Bindless index of the full view
    std::vector<uint32_t> storage;           ///< Bindless storage index per mip
    bool Valid() const { return handle != VK_NULL_HANDLE; }
};

enum class Blend : uint8_t { None, Alpha, Premultiplied, Additive };

struct GraphicsPipelineDesc {
    const char* name{"pipeline"};
    const char* vertex{};
    const char* fragment{};
    std::vector<VkFormat> colors;
    VkFormat depth{VK_FORMAT_UNDEFINED};
    VkSampleCountFlagBits samples{VK_SAMPLE_COUNT_1_BIT};
    VkCullModeFlags cull{VK_CULL_MODE_BACK_BIT};
    bool depthTest{true}, depthWrite{true};
    VkCompareOp compare{VK_COMPARE_OP_GREATER_OR_EQUAL};
    Blend blend{Blend::None};
    bool alphaToCoverage{}, sampleShading{}, depthBias{}, depthClamp{};
    VkPrimitiveTopology topology{VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    std::vector<uint32_t> constants;         ///< Specialization constants with ids 0, 1, 2, ...
};

/// Sampler slots shared with shaders/common.glsl.
enum class SamplerSlot : uint32_t { LinearRepeat, LinearClamp, NearestClamp, AnisotropicRepeat, ShadowCompare, AnisotropicClamp, LinearRepeatClampV, Count };

struct SwapchainInfo {
    uint32_t width{}, height{};
    VkFormat format{};
    VkPresentModeKHR presentMode{};
    uint32_t images{};
};

struct GpuTiming {
    const char* name{};
    double milliseconds{};
};

struct GpuOptions {
    bool validation{};
    bool vsync{true};
    int preferredDevice{-1};
};

class Gpu {
public:
    static constexpr int kFramesInFlight = 2;
    static constexpr uint32_t kMaxTextures = 512;
    static constexpr VkDeviceSize kUploadRing = 48ull << 20;
    static constexpr uint32_t kMaxTimestamps = 64;

    /// Creates the instance, surface and device. Returns an English error text or an empty string.
    std::string Initialize(HINSTANCE instance, HWND window, const std::string& shaderDirectory, const std::string& cacheFile, const GpuOptions& options);
    void Shutdown();
    void WaitIdle() const { vkDeviceWaitIdle(device_); }

    // Resources
    GpuBuffer CreateBuffer(const char* name, VkDeviceSize size, VkBufferUsageFlags usage, bool hostVisible);
    void DestroyBuffer(GpuBuffer& buffer);
    GpuImage CreateImage(const ImageDesc& desc);
    void DestroyImage(GpuImage& image);
    /// Moves the descriptors of a recreated image into the slots of the old one so indices stay valid.
    void RecreateImage(GpuImage& image, const ImageDesc& desc);
    GpuBuffer CreateStaticBuffer(const char* name, const void* data, VkDeviceSize size, VkBufferUsageFlags usage);
    template <class T> GpuBuffer CreateStaticBuffer(const char* name, std::span<const T> data, VkBufferUsageFlags usage) {
        return CreateStaticBuffer(name, data.data(), data.size_bytes(), usage);
    }
    /// Uploads tightly packed texels of mip 0 (all layers or slices) and leaves the image ready for sampling.
    void UploadImage(GpuImage& image, const void* data, VkDeviceSize size, bool generateMips);
    void Name(VkObjectType type, uint64_t handle, const char* name) const;

    // Commands
    void Immediate(const std::function<void(VkCommandBuffer)>& record);
    static void Transition(VkCommandBuffer cmd, GpuImage& image, VkImageLayout layout, VkPipelineStageFlags2 stage, VkAccessFlags2 access, bool discard = false);
    static void MemoryBarrier(VkCommandBuffer cmd, VkPipelineStageFlags2 fromStage, VkAccessFlags2 fromAccess, VkPipelineStageFlags2 toStage, VkAccessFlags2 toAccess);
    void GenerateMips(VkCommandBuffer cmd, GpuImage& image) const;

    // Pipelines
    VkPipeline CreateGraphicsPipeline(const GraphicsPipelineDesc& desc);
    VkPipeline CreateComputePipeline(const char* shader, const std::vector<uint32_t>& constants = {});
    void DestroyPipeline(VkPipeline pipeline) const { vkDestroyPipeline(device_, pipeline, nullptr); }
    void BindGlobals(VkCommandBuffer cmd) const;
    void Push(VkCommandBuffer cmd, const void* data, uint32_t size) const;
    template <class T> void Push(VkCommandBuffer cmd, const T& data) const { Push(cmd, &data, sizeof(T)); }

    // Frame
    struct Frame {
        VkCommandBuffer cmd{};
        uint32_t index{};            ///< 0 .. kFramesInFlight - 1
        uint32_t swapImage{};
        VkImage target{};
        VkImageView targetView{};
    };
    /// Starts a frame. Returns false when the window has no drawable area.
    bool BeginFrame(Frame& frame);
    void EndFrame(Frame& frame);
    /// Transient memory for the current frame.
    struct Upload {
        void* data{};
        VkDeviceAddress address{};
        VkBuffer buffer{};
        VkDeviceSize offset{};
    };
    Upload Allocate(VkDeviceSize size, VkDeviceSize alignment = 64);
    template <class T> Upload AllocateArray(size_t count) { return Allocate(sizeof(T) * std::max<size_t>(count, 1), 64); }

    void SetVsync(bool vsync);
    void RequestResize() { swapchainDirty_ = true; }
    const SwapchainInfo& Swapchain() const { return swapchainInfo_; }
    /// True once after the swapchain extent changed.
    bool ConsumeResized();

    // Timestamps
    void BeginTiming(VkCommandBuffer cmd, const char* name);
    void EndTiming(VkCommandBuffer cmd);
    const std::vector<GpuTiming>& Timings() const { return timings_; }
    /// Time between the first and the last command of a frame, negative before the first measurement.
    double GpuFrameMilliseconds() const { return gpuFrameMs_; }
    /// Time the CPU spent waiting for the GPU or the display since the last call.
    double ConsumeWaitMilliseconds() { return std::exchange(waitMs_, 0.0); }

    /// Copies the finished swapchain image of this frame into host memory after the frame completes.
    void RequestReadback() { readbackRequested_ = true; }
    /// Returns BGRA pixels of the captured frame once available.
    bool FetchReadback(std::vector<uint8_t>& bgra, uint32_t& width, uint32_t& height);

    VkDevice Device() const { return device_; }
    const VkPhysicalDeviceProperties& Properties() const { return properties_; }
    const std::string& DriverDescription() const { return driver_; }
    VkSampleCountFlagBits MaxSamples(VkSampleCountFlagBits wanted) const;
    uint32_t ValidationMessages() const { return validationMessages_; }
    VkDeviceSize AllocatedBytes() const { return allocatedBytes_; }
    void CountValidationMessage() { ++validationMessages_; }

private:
    struct MemoryBlock {
        VkDeviceMemory memory{};
        VkDeviceSize size{};
        void* mapped{};
        uint32_t type{};
        bool linear{};
        struct Range { VkDeviceSize offset, size; };
        std::vector<Range> free;
    };
    struct FrameContext {
        VkCommandPool pool{};
        VkCommandBuffer cmd{};
        VkFence fence{};
        VkSemaphore acquired{};
        GpuBuffer upload;
        VkDeviceSize uploadHead{};
        VkQueryPool queries{};
        std::vector<const char*> timingNames;
        uint32_t queryCount{};
        GpuBuffer readback;
        bool readbackPending{};
        uint32_t readbackWidth{}, readbackHeight{};
    };

    std::string CreateDevice(const GpuOptions& options);
    void CreateDescriptors();
    void CreateSamplers();
    void CreateFrames();
    bool CreateSwapchain();
    void DestroySwapchain();
    GpuAllocation AllocateMemory(const VkMemoryRequirements& requirements, VkMemoryPropertyFlags wanted, VkMemoryPropertyFlags preferred, bool linear);
    /// Serves an allocation from the free space of an existing block of the wanted type.
    bool TakeRange(GpuAllocation& result, const VkMemoryRequirements& requirements, bool map);
    void FreeMemory(const GpuAllocation& allocation);
    VkShaderModule LoadShader(const char* name);
    void WriteDescriptor(uint32_t binding, uint32_t index, VkDescriptorType type, VkImageView view, VkImageLayout layout) const;
    uint32_t AllocateSlot(uint32_t binding);
    GpuImage MakeImage(const ImageDesc& desc);
    void RegisterImage(GpuImage& image, const GpuImage* reuse);

    VkInstance instance_{};
    VkDebugUtilsMessengerEXT messenger_{};
    VkSurfaceKHR surface_{};
    VkPhysicalDevice physical_{};
    VkDevice device_{};
    VkQueue graphicsQueue_{}, presentQueue_{};
    uint32_t graphicsFamily_{}, presentFamily_{};
    VkPhysicalDeviceProperties properties_{};
    VkPhysicalDeviceMemoryProperties memoryProperties_{};
    std::string driver_, shaderDirectory_, cacheFile_;
    VkPipelineCache pipelineCache_{};
    std::vector<MemoryBlock> blocks_;
    VkDeviceSize allocatedBytes_{};

    VkDescriptorSetLayout setLayout_{};
    VkDescriptorPool descriptorPool_{};
    VkDescriptorSet set_{};
    VkPipelineLayout pipelineLayout_{};
    std::array<uint32_t, 16> nextSlot_{};
    std::array<VkSampler, static_cast<size_t>(SamplerSlot::Count)> samplers_{};

    VkSwapchainKHR swapchain_{};
    SwapchainInfo swapchainInfo_;
    std::vector<VkImage> swapImages_;
    std::vector<VkImageView> swapViews_;
    std::vector<VkSemaphore> renderFinished_;
    bool vsync_{true}, swapchainDirty_{}, resized_{};
    bool swapReadable_{};

    std::array<FrameContext, kFramesInFlight> frames_{};
    uint32_t frameIndex_{};
    bool readbackRequested_{};
    std::vector<uint8_t> capture_;
    uint32_t captureWidth_{}, captureHeight_{};
    VkCommandPool immediatePool_{};
    VkFence immediateFence_{};
    std::vector<GpuTiming> timings_;
    double gpuFrameMs_{-1.0};
    double waitMs_{};
    uint32_t validationMessages_{};
};

}  // namespace bw
