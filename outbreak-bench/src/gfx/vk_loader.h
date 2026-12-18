// Outbreak Bench - minimal dynamic Vulkan loader.
// The Vulkan library is opened at run time (vulkan-1.dll / libvulkan.so), so no Vulkan SDK or import library is needed to
// build, and a missing driver produces a readable error message instead of a start-up crash.
#pragma once

#include "core/common.h"

#define VK_NO_PROTOTYPES
#if defined(OB_WINDOWS)
#define VK_USE_PLATFORM_WIN32_KHR
#elif defined(OB_ANDROID)
#define VK_USE_PLATFORM_ANDROID_KHR
#elif defined(OB_LINUX) && defined(OB_ENABLE_XCB)
#define VK_USE_PLATFORM_XCB_KHR
#endif
#include <vulkan/vulkan.h>

// X-macro lists --------------------------------------------------------------------------------------------------
#define OB_VK_GLOBAL_FUNCS(X)              \
  X(vkCreateInstance)                      \
  X(vkEnumerateInstanceExtensionProperties) \
  X(vkEnumerateInstanceLayerProperties)

#if defined(OB_WINDOWS)
#define OB_VK_PLATFORM_INSTANCE_FUNCS(X) X(vkCreateWin32SurfaceKHR)
#elif defined(OB_ANDROID)
#define OB_VK_PLATFORM_INSTANCE_FUNCS(X) X(vkCreateAndroidSurfaceKHR)
#elif defined(OB_LINUX) && defined(OB_ENABLE_XCB)
#define OB_VK_PLATFORM_INSTANCE_FUNCS(X) X(vkCreateXcbSurfaceKHR)
#else
#define OB_VK_PLATFORM_INSTANCE_FUNCS(X)
#endif

#define OB_VK_INSTANCE_FUNCS(X)                       \
  X(vkDestroyInstance)                                \
  X(vkEnumeratePhysicalDevices)                       \
  X(vkGetPhysicalDeviceProperties)                    \
  X(vkGetPhysicalDeviceFeatures)                      \
  X(vkGetPhysicalDeviceMemoryProperties)              \
  X(vkGetPhysicalDeviceQueueFamilyProperties)         \
  X(vkGetPhysicalDeviceFormatProperties)              \
  X(vkEnumerateDeviceExtensionProperties)             \
  X(vkCreateDevice)                                   \
  X(vkGetDeviceProcAddr)                              \
  X(vkDestroySurfaceKHR)                              \
  X(vkGetPhysicalDeviceSurfaceSupportKHR)             \
  X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)        \
  X(vkGetPhysicalDeviceSurfaceFormatsKHR)             \
  X(vkGetPhysicalDeviceSurfacePresentModesKHR)        \
  OB_VK_PLATFORM_INSTANCE_FUNCS(X)

// optional (may stay null)
#define OB_VK_INSTANCE_OPTIONAL_FUNCS(X)              \
  X(vkGetPhysicalDeviceProperties2)                   \
  X(vkCreateDebugUtilsMessengerEXT)                   \
  X(vkDestroyDebugUtilsMessengerEXT)

#define OB_VK_DEVICE_FUNCS(X)                         \
  X(vkDestroyDevice)                                  \
  X(vkGetDeviceQueue)                                 \
  X(vkQueueSubmit)                                    \
  X(vkQueueWaitIdle)                                  \
  X(vkDeviceWaitIdle)                                 \
  X(vkAllocateMemory)                                 \
  X(vkFreeMemory)                                     \
  X(vkMapMemory)                                      \
  X(vkUnmapMemory)                                    \
  X(vkFlushMappedMemoryRanges)                        \
  X(vkInvalidateMappedMemoryRanges)                   \
  X(vkBindBufferMemory)                               \
  X(vkBindImageMemory)                                \
  X(vkGetBufferMemoryRequirements)                    \
  X(vkGetImageMemoryRequirements)                     \
  X(vkCreateBuffer)                                   \
  X(vkDestroyBuffer)                                  \
  X(vkCreateImage)                                    \
  X(vkDestroyImage)                                   \
  X(vkCreateImageView)                                \
  X(vkDestroyImageView)                               \
  X(vkCreateSampler)                                  \
  X(vkDestroySampler)                                 \
  X(vkCreateShaderModule)                             \
  X(vkDestroyShaderModule)                            \
  X(vkCreatePipelineLayout)                           \
  X(vkDestroyPipelineLayout)                          \
  X(vkCreatePipelineCache)                            \
  X(vkDestroyPipelineCache)                           \
  X(vkGetPipelineCacheData)                           \
  X(vkCreateGraphicsPipelines)                        \
  X(vkDestroyPipeline)                                \
  X(vkCreateDescriptorSetLayout)                      \
  X(vkDestroyDescriptorSetLayout)                     \
  X(vkCreateDescriptorPool)                           \
  X(vkDestroyDescriptorPool)                          \
  X(vkAllocateDescriptorSets)                         \
  X(vkUpdateDescriptorSets)                           \
  X(vkCreateRenderPass)                               \
  X(vkDestroyRenderPass)                              \
  X(vkCreateFramebuffer)                              \
  X(vkDestroyFramebuffer)                             \
  X(vkCreateCommandPool)                              \
  X(vkDestroyCommandPool)                             \
  X(vkResetCommandPool)                               \
  X(vkAllocateCommandBuffers)                         \
  X(vkFreeCommandBuffers)                             \
  X(vkBeginCommandBuffer)                             \
  X(vkEndCommandBuffer)                               \
  X(vkResetCommandBuffer)                             \
  X(vkCmdBeginRenderPass)                             \
  X(vkCmdEndRenderPass)                               \
  X(vkCmdNextSubpass)                                 \
  X(vkCmdBindPipeline)                                \
  X(vkCmdBindDescriptorSets)                          \
  X(vkCmdBindVertexBuffers)                           \
  X(vkCmdBindIndexBuffer)                             \
  X(vkCmdDraw)                                        \
  X(vkCmdDrawIndexed)                                 \
  X(vkCmdSetViewport)                                 \
  X(vkCmdSetScissor)                                  \
  X(vkCmdSetDepthBias)                                \
  X(vkCmdPushConstants)                               \
  X(vkCmdCopyBuffer)                                  \
  X(vkCmdCopyBufferToImage)                           \
  X(vkCmdCopyImageToBuffer)                           \
  X(vkCmdCopyImage)                                   \
  X(vkCmdBlitImage)                                   \
  X(vkCmdPipelineBarrier)                             \
  X(vkCmdFillBuffer)                                  \
  X(vkCmdWriteTimestamp)                              \
  X(vkCmdResetQueryPool)                              \
  X(vkCreateQueryPool)                                \
  X(vkDestroyQueryPool)                               \
  X(vkGetQueryPoolResults)                            \
  X(vkCreateFence)                                    \
  X(vkDestroyFence)                                   \
  X(vkWaitForFences)                                  \
  X(vkResetFences)                                    \
  X(vkGetFenceStatus)                                 \
  X(vkCreateSemaphore)                                \
  X(vkDestroySemaphore)                               \
  X(vkCreateSwapchainKHR)                             \
  X(vkDestroySwapchainKHR)                            \
  X(vkGetSwapchainImagesKHR)                          \
  X(vkAcquireNextImageKHR)                            \
  X(vkQueuePresentKHR)

// Declarations ---------------------------------------------------------------------------------------------------
extern PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr;
#define OB_VK_DECL(name) extern PFN_##name name;
OB_VK_GLOBAL_FUNCS(OB_VK_DECL)
OB_VK_INSTANCE_FUNCS(OB_VK_DECL)
OB_VK_INSTANCE_OPTIONAL_FUNCS(OB_VK_DECL)
OB_VK_DEVICE_FUNCS(OB_VK_DECL)
#undef OB_VK_DECL

namespace ob {
// Opens the Vulkan runtime library and resolves the global entry points.
bool vkLoadLibrary(std::string* error);
void vkLoadInstanceFunctions(VkInstance instance);
void vkLoadDeviceFunctions(VkDevice device);
const char* vkResultName(VkResult r);
}  // namespace ob

#define VK_CHECK(expr)                                                                                  \
  do {                                                                                                  \
    VkResult _r = (expr);                                                                               \
    if (_r != VK_SUCCESS) ::ob::fatal("Vulkan error %s at %s:%d (%s)", ::ob::vkResultName(_r), __FILE__, __LINE__, #expr); \
  } while (0)
