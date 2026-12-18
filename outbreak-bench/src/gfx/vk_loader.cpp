#include "gfx/vk_loader.h"

#if defined(OB_WINDOWS)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = nullptr;
#define OB_VK_DEF(name) PFN_##name name = nullptr;
OB_VK_GLOBAL_FUNCS(OB_VK_DEF)
OB_VK_INSTANCE_FUNCS(OB_VK_DEF)
OB_VK_INSTANCE_OPTIONAL_FUNCS(OB_VK_DEF)
OB_VK_DEVICE_FUNCS(OB_VK_DEF)
#undef OB_VK_DEF

namespace ob {

static void* g_lib = nullptr;

bool vkLoadLibrary(std::string* error) {
  if (g_lib) return true;
#if defined(OB_WINDOWS)
  HMODULE m = LoadLibraryA("vulkan-1.dll");
  if (!m) {
    if (error) *error = "vulkan-1.dll was not found. Please install/update your GPU driver (Vulkan runtime).";
    return false;
  }
  g_lib = (void*)m;
  vkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)GetProcAddress(m, "vkGetInstanceProcAddr");
#else
  const char* names[] = {"libvulkan.so.1", "libvulkan.so"};
  for (const char* n : names) {
    g_lib = dlopen(n, RTLD_NOW | RTLD_LOCAL);
    if (g_lib) break;
  }
  if (!g_lib) {
    if (error) *error = "libvulkan could not be loaded: this device has no Vulkan driver.";
    return false;
  }
  vkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)dlsym(g_lib, "vkGetInstanceProcAddr");
#endif
  if (!vkGetInstanceProcAddr) {
    if (error) *error = "vkGetInstanceProcAddr is missing from the Vulkan library.";
    return false;
  }
#define OB_VK_LOAD(name) name = (PFN_##name)vkGetInstanceProcAddr(nullptr, #name);
  OB_VK_GLOBAL_FUNCS(OB_VK_LOAD)
#undef OB_VK_LOAD
  if (!vkCreateInstance) {
    if (error) *error = "Failed to resolve vkCreateInstance.";
    return false;
  }
  return true;
}

void vkLoadInstanceFunctions(VkInstance instance) {
#define OB_VK_LOAD(name) name = (PFN_##name)vkGetInstanceProcAddr(instance, #name);
  OB_VK_INSTANCE_FUNCS(OB_VK_LOAD)
  OB_VK_INSTANCE_OPTIONAL_FUNCS(OB_VK_LOAD)
#undef OB_VK_LOAD
}

void vkLoadDeviceFunctions(VkDevice device) {
#define OB_VK_LOAD(name) name = (PFN_##name)vkGetDeviceProcAddr(device, #name);
  OB_VK_DEVICE_FUNCS(OB_VK_LOAD)
#undef OB_VK_LOAD
}

const char* vkResultName(VkResult r) {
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
    case VK_ERROR_FRAGMENTED_POOL: return "VK_ERROR_FRAGMENTED_POOL";
    case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
    case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR: return "VK_ERROR_NATIVE_WINDOW_IN_USE_KHR";
    case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
    default: return "VK_ERROR_(other)";
  }
}

}  // namespace ob
