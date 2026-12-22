// Vulkan entry points resolved at run time from the system loader. The project uses the official
// headers only and does not link against an import library, so a missing driver can be reported in English.
#pragma once

#define VK_NO_PROTOTYPES
#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <vulkan/vulkan.h>

#include <string>

#define BW_VK_GLOBAL_FUNCTIONS(X) \
    X(vkCreateInstance) X(vkEnumerateInstanceVersion) X(vkEnumerateInstanceLayerProperties) X(vkEnumerateInstanceExtensionProperties)

#define BW_VK_INSTANCE_FUNCTIONS(X)                                                                                                    \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties2) X(vkGetPhysicalDeviceFeatures2)               \
    X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceFormatProperties)          \
    X(vkEnumerateDeviceExtensionProperties) X(vkCreateDevice) X(vkGetDeviceProcAddr) X(vkCreateWin32SurfaceKHR) X(vkDestroySurfaceKHR) \
    X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) X(vkGetPhysicalDeviceSurfaceFormatsKHR)       \
    X(vkGetPhysicalDeviceSurfacePresentModesKHR)

#define BW_VK_INSTANCE_OPTIONAL_FUNCTIONS(X) \
    X(vkCreateDebugUtilsMessengerEXT) X(vkDestroyDebugUtilsMessengerEXT) X(vkSetDebugUtilsObjectNameEXT)

#define BW_VK_DEVICE_FUNCTIONS(X)                                                                                                   \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) X(vkAllocateMemory) X(vkFreeMemory) X(vkMapMemory)                   \
    X(vkBindBufferMemory) X(vkBindImageMemory) X(vkGetBufferMemoryRequirements) X(vkGetImageMemoryRequirements)                     \
    X(vkCreateBuffer) X(vkDestroyBuffer) X(vkCreateImage) X(vkDestroyImage) X(vkCreateImageView) X(vkDestroyImageView)              \
    X(vkGetBufferDeviceAddress) X(vkCreateSampler) X(vkDestroySampler) X(vkCreateShaderModule) X(vkDestroyShaderModule)             \
    X(vkCreatePipelineCache) X(vkDestroyPipelineCache) X(vkGetPipelineCacheData) X(vkCreatePipelineLayout)                          \
    X(vkDestroyPipelineLayout) X(vkCreateGraphicsPipelines) X(vkCreateComputePipelines) X(vkDestroyPipeline)                        \
    X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool)             \
    X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkResetCommandPool)      \
    X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkCreateFence) X(vkDestroyFence) X(vkWaitForFences) \
    X(vkResetFences) X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkQueueSubmit2) X(vkQueueWaitIdle) X(vkCreateQueryPool)           \
    X(vkDestroyQueryPool) X(vkGetQueryPoolResults) X(vkResetQueryPool) X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR)             \
    X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) X(vkQueuePresentKHR) X(vkCmdPipelineBarrier2) X(vkCmdCopyBuffer)            \
    X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) X(vkCmdCopyImage) X(vkCmdBlitImage) X(vkCmdFillBuffer)                      \
    X(vkCmdBeginRendering) X(vkCmdEndRendering) X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdPushConstants)               \
    X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdSetDepthBias) X(vkCmdBindIndexBuffer) X(vkCmdDraw) X(vkCmdDrawIndexed)            \
    X(vkCmdDrawIndexedIndirect) X(vkCmdDispatch) X(vkCmdWriteTimestamp2) X(vkCmdClearColorImage)

#define BW_VK_DECLARE(name) extern PFN_##name name;
BW_VK_GLOBAL_FUNCTIONS(BW_VK_DECLARE)
BW_VK_INSTANCE_FUNCTIONS(BW_VK_DECLARE)
BW_VK_INSTANCE_OPTIONAL_FUNCTIONS(BW_VK_DECLARE)
BW_VK_DEVICE_FUNCTIONS(BW_VK_DECLARE)
#undef BW_VK_DECLARE

namespace bw {

/// Loads vulkan-1.dll and the global functions. Returns an English error text on failure.
std::string LoadVulkanLoader();
bool LoadInstanceFunctions(VkInstance instance);
bool LoadDeviceFunctions(VkDevice device);
/// Symbolic name of a result code for log messages.
const char* VulkanResultName(VkResult result);

}  // namespace bw
