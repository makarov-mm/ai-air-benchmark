#include "render/vulkan_api.h"

#include <format>

#define BW_VK_DEFINE(name) PFN_##name name = nullptr;
BW_VK_GLOBAL_FUNCTIONS(BW_VK_DEFINE)
BW_VK_INSTANCE_FUNCTIONS(BW_VK_DEFINE)
BW_VK_INSTANCE_OPTIONAL_FUNCTIONS(BW_VK_DEFINE)
BW_VK_DEVICE_FUNCTIONS(BW_VK_DEFINE)
#undef BW_VK_DEFINE

namespace bw {
namespace {
PFN_vkGetInstanceProcAddr gGetInstanceProcAddr = nullptr;
}

std::string LoadVulkanLoader() {
    const HMODULE module = LoadLibraryW(L"vulkan-1.dll");
    if (!module) return std::format("The Vulkan loader (vulkan-1.dll) was not found. Install a graphics driver with Vulkan 1.3 support. System error code {}.", GetLastError());
    gGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(reinterpret_cast<void*>(GetProcAddress(module, "vkGetInstanceProcAddr")));
    if (!gGetInstanceProcAddr) return "The Vulkan loader is damaged: vkGetInstanceProcAddr is missing.";
    bool complete = true;
#define BW_VK_LOAD(name)                                                          \
    name = reinterpret_cast<PFN_##name>(gGetInstanceProcAddr(VK_NULL_HANDLE, #name)); \
    complete = complete && name != nullptr;
    BW_VK_GLOBAL_FUNCTIONS(BW_VK_LOAD)
#undef BW_VK_LOAD
    return complete ? std::string{} : std::string{"The installed Vulkan loader is too old. Vulkan 1.3 is required."};
}

bool LoadInstanceFunctions(VkInstance instance) {
    bool complete = true;
#define BW_VK_LOAD(name)                                                    \
    name = reinterpret_cast<PFN_##name>(gGetInstanceProcAddr(instance, #name)); \
    complete = complete && name != nullptr;
    BW_VK_INSTANCE_FUNCTIONS(BW_VK_LOAD)
#undef BW_VK_LOAD
#define BW_VK_LOAD(name) name = reinterpret_cast<PFN_##name>(gGetInstanceProcAddr(instance, #name));
    BW_VK_INSTANCE_OPTIONAL_FUNCTIONS(BW_VK_LOAD)
#undef BW_VK_LOAD
    return complete;
}

bool LoadDeviceFunctions(VkDevice device) {
    bool complete = true;
#define BW_VK_LOAD(name)                                                 \
    name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name)); \
    complete = complete && name != nullptr;
    BW_VK_DEVICE_FUNCTIONS(BW_VK_LOAD)
#undef BW_VK_LOAD
    return complete;
}

const char* VulkanResultName(VkResult result) {
    switch (result) {
    case VK_SUCCESS: return "VK_SUCCESS";
    case VK_NOT_READY: return "VK_NOT_READY";
    case VK_TIMEOUT: return "VK_TIMEOUT";
    case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
    case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
    case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
    case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
    case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
    case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
    case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
    case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
    case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
    case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
    case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR: return "VK_ERROR_NATIVE_WINDOW_IN_USE_KHR";
    case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
    default: return "VK_ERROR_OTHER";
    }
}

}  // namespace bw
