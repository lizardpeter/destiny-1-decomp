// Vulkan entry points for the native renderer (d1-native's own loader).
//
// The Vulkan loader (vulkan-1.dll / libvulkan.so.1) is opened at run time; every function the
// native renderer uses is listed once below and resolved through vkGetInstanceProcAddr /
// vkGetDeviceProcAddr. Headers: Khronos Vulkan-Headers (fetched by CMake), VK_NO_PROTOTYPES.
#pragma once
#include <string>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#ifndef VULKAN_WIN32_H_  // (its functions the renderer uses; the header needs windows.h)
typedef VkResult(VKAPI_PTR* PFN_vkAcquireFullScreenExclusiveModeEXT)(VkDevice, VkSwapchainKHR);
typedef VkResult(VKAPI_PTR* PFN_vkReleaseFullScreenExclusiveModeEXT)(VkDevice, VkSwapchainKHR);
#endif

#define D1_VK_GLOBAL_FUNCS(X) \
    X(vkCreateInstance) X(vkEnumerateInstanceVersion) X(vkEnumerateInstanceExtensionProperties) \
    X(vkEnumerateInstanceLayerProperties)

#define D1_VK_INSTANCE_FUNCS(X) \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties2) \
    X(vkGetPhysicalDeviceFeatures2) X(vkGetPhysicalDeviceQueueFamilyProperties) \
    X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceMemoryProperties2) X(vkGetPhysicalDeviceFormatProperties) X(vkCreateDevice) \
    X(vkGetDeviceProcAddr) X(vkEnumerateDeviceExtensionProperties) X(vkDestroySurfaceKHR) \
    X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) \
    X(vkGetPhysicalDeviceSurfaceFormatsKHR) X(vkGetPhysicalDeviceSurfacePresentModesKHR)

#define D1_VK_DEVICE_FUNCS(X) \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) X(vkQueueSubmit2) X(vkQueueWaitIdle) \
    X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkResetCommandPool) X(vkAllocateCommandBuffers) \
    X(vkFreeCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkResetCommandBuffer) \
    X(vkCreateFence) X(vkDestroyFence) X(vkWaitForFences) X(vkResetFences) X(vkGetFenceStatus) \
    X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkWaitSemaphores) X(vkGetSemaphoreCounterValue) \
    X(vkSignalSemaphore) \
    X(vkAllocateMemory) X(vkFreeMemory) X(vkMapMemory) X(vkUnmapMemory) X(vkFlushMappedMemoryRanges) \
    X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) X(vkGetBufferMemoryRequirements2) X(vkBindBufferMemory) \
    X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkGetImageMemoryRequirements2) X(vkBindImageMemory) \
    X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateSampler) X(vkDestroySampler) \
    X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) \
    X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) X(vkCreateGraphicsPipelines) \
    X(vkCreateComputePipelines) X(vkDestroyPipeline) X(vkCreatePipelineCache) X(vkGetPipelineCacheData) \
    X(vkDestroyPipelineCache) \
    X(vkCmdPipelineBarrier2) X(vkCmdBeginRendering) X(vkCmdEndRendering) X(vkCmdBindPipeline) \
    X(vkCmdBindVertexBuffers) X(vkCmdBindIndexBuffer) X(vkCmdDraw) \
    X(vkCmdDrawIndexed) X(vkCmdDrawIndexedIndirect) X(vkCmdExecuteCommands) X(vkCmdDispatch) X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdCopyBuffer) \
    X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) X(vkCmdBlitImage) X(vkCmdClearColorImage) \
    X(vkCmdClearDepthStencilImage) X(vkCmdSetStencilReference) X(vkCmdSetCullMode) X(vkCmdSetFrontFace) X(vkCmdSetDepthBiasEnable) X(vkCmdSetDepthTestEnable) X(vkCmdSetDepthBoundsTestEnable) X(vkCmdSetDepthBounds) X(vkCmdSetDepthWriteEnable) X(vkCmdSetDepthCompareOp) X(vkCmdSetStencilTestEnable) X(vkCmdSetStencilOp) X(vkCmdPushConstants) X(vkCmdClearAttachments) \
    X(vkCmdSetDepthBias) X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) X(vkResetDescriptorPool) \
    X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkCmdBindDescriptorSets) X(vkCmdSetStencilCompareMask) X(vkCmdSetStencilWriteMask) X(vkCmdCopyImage) X(vkCmdBindVertexBuffers2) \
    X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) \
    X(vkQueuePresentKHR) \
    X(vkCreateQueryPool) X(vkDestroyQueryPool) X(vkCmdBeginQuery) X(vkCmdEndQuery) X(vkCmdResetQueryPool) \
    X(vkGetQueryPoolResults) X(vkCmdCopyQueryPoolResults) X(vkCmdFillBuffer) X(vkCmdWriteTimestamp2)

// optional (VK_EXT_conditional_rendering: GCN draw predication;
// VK_EXT_full_screen_exclusive: Windows' exclusive fullscreen;
// VK_NV_low_latency2: NVIDIA Reflex; VK_AMD_anti_lag: AMD Radeon Anti-Lag 2)
#define D1_VK_OPTIONAL_DEVICE_FUNCS(X) X(vkCmdBeginConditionalRenderingEXT) X(vkCmdEndConditionalRenderingEXT) \
    X(vkAcquireFullScreenExclusiveModeEXT) X(vkReleaseFullScreenExclusiveModeEXT) \
    X(vkSetLatencySleepModeNV) X(vkLatencySleepNV) X(vkSetLatencyMarkerNV) X(vkAntiLagUpdateAMD)

// The functions belong to one instance and one device: whoever opens another beside the game's (the shader check,
// check/vk_check.cpp) needs a set of its own, in a namespace of its own.
#ifndef D1_VK_SPACE
#define D1_VK_SPACE vk
#endif
namespace d1::D1_VK_SPACE {

#define D1_VK_DECLARE(f) extern PFN_##f f;
D1_VK_GLOBAL_FUNCS(D1_VK_DECLARE)
D1_VK_INSTANCE_FUNCS(D1_VK_DECLARE)
D1_VK_DEVICE_FUNCS(D1_VK_DECLARE)
D1_VK_OPTIONAL_DEVICE_FUNCS(D1_VK_DECLARE)
#undef D1_VK_DECLARE

// The native renderer's Vulkan context.
struct Context {
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice gpu = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queue_family = 0;
    uint32_t api_version = 0;
    VkPhysicalDeviceProperties props{};
    VkPhysicalDeviceMemoryProperties memory{};
    bool host_image_copy = false;     // VK 1.4 hostImageCopy feature
    float max_anisotropy = 0;         // samplerAnisotropy's maxSamplerAnisotropy; 0 without the feature
    bool conditional_rendering = false;  // VK_EXT_conditional_rendering
    bool memory_budget = false;          // VK_EXT_memory_budget
    bool exclusive_fullscreen = false;   // VK_EXT_full_screen_exclusive (Windows)
    bool reflex = false;                 // VK_NV_low_latency2 with VK_KHR_present_id
    bool anti_lag = false;               // VK_AMD_anti_lag
    uint64_t robust_uniform_alignment = 0;  // VK_EXT_robustness2: the size reads past a uniform range return 0 beyond
    std::string pipeline_caps;  // what this GPU offers for building pipelines (logged; decides the shader-compile design)
    bool multi_draw_indirect = false;
    bool special_floats = false;         // shaders may ask for exact infinities, NaN and signed zeros (shaderSignedZeroInfNanPreserveFloat32)
    bool depth_bounds = false;           // the depth bounds test
    bool unified_layouts = false;        // VK_KHR_unified_image_layouts
    bool unused_attachments = false;     // VK_EXT_dynamic_rendering_unused_attachments
    bool occlusion_precise = false;      // exact sample counts from occlusion queries
    char name[256] = {};
};

// Opens the loader, creates a Vulkan 1.4 instance and device with the features the native
// renderer needs (dynamic rendering, synchronization2, push descriptors, maintenance5/6,
// demote-to-helper, quad subgroup operations, gather offsets, timeline semaphores).
// `gpu_index` < 0 picks the first discrete GPU, else integrated, else anything.
// Returns false with `error` set when Vulkan 1.4 or a required feature is missing.
bool create_context(Context& ctx, int gpu_index, const char** instance_extensions, uint32_t num_instance_extensions,
                    char* error, size_t error_size);
void destroy_context(Context& ctx);

uint32_t find_memory_type(const Context& ctx, uint32_t type_bits, VkMemoryPropertyFlags want);

// Window surfaces. The instance must have been created with surface_instance_extensions().
enum class WindowSystem { Headless, Win32, Xlib };
// VK_KHR_surface plus the platform's surface extension, if the loader offers them (else 0), and, if there, the HDR colour
// spaces and what exclusive fullscreen is asked about with (Windows).
uint32_t surface_instance_extensions(WindowSystem ws, const char** out /* 4 entries */);
// display: HINSTANCE (Win32) or Display* (Xlib); window: HWND or X11 Window.
bool create_surface(const Context& ctx, WindowSystem ws, void* display, uint64_t window, VkSurfaceKHR* out);

// Exclusive fullscreen (Windows): whether a window of this surface can have the display (an HMONITOR) to itself, and what
// says so when its swapchain is made (lives as long as that call's pNext needs it). Monitor 0: the display is to stay the
// desktop's, whatever the driver would do by itself for a window that covers it.
bool exclusive_supported(const Context& ctx, VkSurfaceKHR surface, uint64_t monitor);
class ExclusiveRequest {
public:
    explicit ExclusiveRequest(uint64_t monitor);
    // (next: what else that call is told)
    const void* chain(const void* next = nullptr) { return win32_.pNext = next, &info_; }

private:
    struct Win32Info {  // (VkSurfaceFullScreenExclusiveWin32InfoEXT, vulkan_win32.h)
        VkStructureType sType;
        const void* pNext;
        void* hmonitor;
    } win32_;
    struct Info {  // (VkSurfaceFullScreenExclusiveInfoEXT)
        VkStructureType sType;
        void* pNext;
        int32_t exclusive;
    } info_;
};

}  // namespace d1::D1_VK_SPACE
