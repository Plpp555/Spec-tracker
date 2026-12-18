#include "gfx/gfx_device.h"

#include "core/mathx.h"

#include <cstring>

namespace ob {

const char* gpuVendorName(u32 id) {
  switch (id) {
    case 0x10DE: return "NVIDIA";
    case 0x1002: return "AMD";
    case 0x8086: return "Intel";
    case 0x5143: return "Qualcomm";
    case 0x13B5: return "ARM";
    case 0x1010: return "Imagination";
    case 0x144D: return "Samsung";
    case 0x106B: return "Apple";
    case 0x1AE0: return "Google";
    case 0x10005: return "Mesa";
    case 0x1414: return "Microsoft";
    case 0x14E4: return "Broadcom";
    case 0x19E5: return "Huawei";
    default: return "Unknown";
  }
}

std::string GpuInfo::apiString() const {
  char b[32];
  snprintf(b, sizeof(b), "%u.%u.%u", VK_API_VERSION_MAJOR(apiVersion), VK_API_VERSION_MINOR(apiVersion), VK_API_VERSION_PATCH(apiVersion));
  return b;
}

std::string GpuInfo::driverString() const {
  char b[96];
  if (vendorId == 0x10DE)
    snprintf(b, sizeof(b), "%u.%u.%u.%u", (driverVersion >> 22) & 0x3ff, (driverVersion >> 14) & 0xff, (driverVersion >> 6) & 0xff, driverVersion & 0x3f);
  else if (vendorId == 0x8086)
    snprintf(b, sizeof(b), "%u.%u", driverVersion >> 14, driverVersion & 0x3fff);
  else
    snprintf(b, sizeof(b), "%u.%u.%u", VK_API_VERSION_MAJOR(driverVersion), VK_API_VERSION_MINOR(driverVersion), VK_API_VERSION_PATCH(driverVersion));
  std::string s = b;
  if (!driverName.empty()) s = driverName + " " + s;
  if (!driverInfo.empty()) s += " (" + driverInfo + ")";
  return s;
}

static VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT,
                                                    const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
  if (sev & (VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT))
    OB_ERR("[vk] %s", data->pMessage);
  else if (sev & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
    OB_WARN("[vk] %s", data->pMessage);
  return VK_FALSE;
}

static bool hasExt(const std::vector<VkExtensionProperties>& v, const char* name) {
  for (auto& e : v)
    if (std::strcmp(e.extensionName, name) == 0) return true;
  return false;
}

bool GfxDevice::init(const GfxConfig& cfg, std::string* error) {
  wantSurface_ = cfg.wantSurface;
  if (!vkLoadLibrary(error)) return false;

  uint32_t n = 0;
  vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
  std::vector<VkExtensionProperties> iexts(n);
  vkEnumerateInstanceExtensionProperties(nullptr, &n, iexts.data());

  std::vector<const char*> extNames;
  haveSurfaceExt_ = false;
  if (cfg.wantSurface && hasExt(iexts, VK_KHR_SURFACE_EXTENSION_NAME)) {
#if defined(OB_WINDOWS)
    const char* plat = VK_KHR_WIN32_SURFACE_EXTENSION_NAME;
#elif defined(OB_ANDROID)
    const char* plat = VK_KHR_ANDROID_SURFACE_EXTENSION_NAME;
#elif defined(OB_LINUX) && defined(OB_ENABLE_XCB)
    const char* plat = VK_KHR_XCB_SURFACE_EXTENSION_NAME;
#else
    const char* plat = nullptr;
#endif
    if (plat && hasExt(iexts, plat)) {
      extNames.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
      extNames.push_back(plat);
      haveSurfaceExt_ = true;
    }
  }
  bool debugUtils = false;
  std::vector<const char*> layers;
  if (cfg.validation) {
    uint32_t ln = 0;
    vkEnumerateInstanceLayerProperties(&ln, nullptr);
    std::vector<VkLayerProperties> lp(ln);
    vkEnumerateInstanceLayerProperties(&ln, lp.data());
    for (auto& l : lp)
      if (std::strcmp(l.layerName, "VK_LAYER_KHRONOS_validation") == 0) layers.push_back("VK_LAYER_KHRONOS_validation");
    if (layers.empty()) OB_WARN("Validation requested but VK_LAYER_KHRONOS_validation is not installed");
    if (hasExt(iexts, VK_EXT_DEBUG_UTILS_EXTENSION_NAME)) {
      extNames.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
      debugUtils = true;
    }
  }
  bool props2Ext = false;
  if (hasExt(iexts, VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME)) {
    extNames.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
    props2Ext = true;
  }

  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = cfg.appName.c_str();
  app.applicationVersion = 1;
  app.pEngineName = "OutbreakBench";
  app.engineVersion = 1;
  app.apiVersion = VK_API_VERSION_1_0;
  VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ici.pApplicationInfo = &app;
  ici.enabledExtensionCount = (u32)extNames.size();
  ici.ppEnabledExtensionNames = extNames.data();
  ici.enabledLayerCount = (u32)layers.size();
  ici.ppEnabledLayerNames = layers.data();
  VkResult r = vkCreateInstance(&ici, nullptr, &instance_);
  if (r != VK_SUCCESS) {
    if (error) *error = std::string("vkCreateInstance failed: ") + vkResultName(r);
    return false;
  }
  vkLoadInstanceFunctions(instance_);
  if (!vkGetPhysicalDeviceProperties2 && props2Ext)
    vkGetPhysicalDeviceProperties2 = (PFN_vkGetPhysicalDeviceProperties2)vkGetInstanceProcAddr(instance_, "vkGetPhysicalDeviceProperties2KHR");

  if (debugUtils && vkCreateDebugUtilsMessengerEXT) {
    VkDebugUtilsMessengerCreateInfoEXT mci{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    mci.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    mci.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                      VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    mci.pfnUserCallback = debugCallback;
    vkCreateDebugUtilsMessengerEXT(instance_, &mci, nullptr, &messenger_);
  }

  if (!pickPhysicalDevice(cfg, error)) return false;

  // ---- logical device -------------------------------------------------------------------------------------
  uint32_t dn = 0;
  vkEnumerateDeviceExtensionProperties(phys_, nullptr, &dn, nullptr);
  std::vector<VkExtensionProperties> dexts(dn);
  vkEnumerateDeviceExtensionProperties(phys_, nullptr, &dn, dexts.data());
  std::vector<const char*> devExts;
  haveSwapchainExt_ = haveSurfaceExt_ && hasExt(dexts, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
  if (haveSwapchainExt_) devExts.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
  bool driverProps = hasExt(dexts, "VK_KHR_driver_properties") || props_.apiVersion >= VK_API_VERSION_1_2;
  if (hasExt(dexts, "VK_KHR_portability_subset")) devExts.push_back("VK_KHR_portability_subset");

  VkPhysicalDeviceFeatures supported{};
  vkGetPhysicalDeviceFeatures(phys_, &supported);
  enabledFeatures_ = VkPhysicalDeviceFeatures{};
  if (supported.samplerAnisotropy) enabledFeatures_.samplerAnisotropy = VK_TRUE;
  if (supported.depthClamp) enabledFeatures_.depthClamp = VK_TRUE;
  supportsAnisotropy = supported.samplerAnisotropy == VK_TRUE;
  supportsDepthClamp = supported.depthClamp == VK_TRUE;

  float prio = 1.f;
  VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  qci.queueFamilyIndex = queueFamily_;
  qci.queueCount = 1;
  qci.pQueuePriorities = &prio;
  VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
  dci.queueCreateInfoCount = 1;
  dci.pQueueCreateInfos = &qci;
  dci.enabledExtensionCount = (u32)devExts.size();
  dci.ppEnabledExtensionNames = devExts.data();
  dci.pEnabledFeatures = &enabledFeatures_;
  r = vkCreateDevice(phys_, &dci, nullptr, &dev_);
  if (r != VK_SUCCESS) {
    if (error) *error = std::string("vkCreateDevice failed: ") + vkResultName(r);
    return false;
  }
  vkLoadDeviceFunctions(dev_);
  vkGetDeviceQueue(dev_, queueFamily_, 0, &queue_);

  // driver identification (optional)
  if (vkGetPhysicalDeviceProperties2 && driverProps && props_.apiVersion >= VK_API_VERSION_1_1) {
    VkPhysicalDeviceDriverProperties dp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    p2.pNext = &dp;
    vkGetPhysicalDeviceProperties2(phys_, &p2);
    gpu_.driverName = dp.driverName;
    gpu_.driverInfo = dp.driverInfo;
  }

  VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  cpi.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cpi.queueFamilyIndex = queueFamily_;
  VK_CHECK(vkCreateCommandPool(dev_, &cpi, nullptr, &oneShotPool_));

  VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 32},
                                  {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 64},
                                  {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 256}};
  VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dpi.maxSets = 128;
  dpi.poolSizeCount = 3;
  dpi.pPoolSizes = sizes;
  VK_CHECK(vkCreateDescriptorPool(dev_, &dpi, nullptr, &descPool_));

  VkPipelineCacheCreateInfo pci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
  VK_CHECK(vkCreatePipelineCache(dev_, &pci, nullptr, &pipelineCache_));

  queryFormats();
  OB_LOG("GPU: %s [%s] Vulkan %s, driver %s, %s memory, HDR=%d depth=%d shadow=%d", gpu_.name.c_str(), gpu_.vendor.c_str(),
         gpu_.apiString().c_str(), gpu_.driverString().c_str(), gpu_.unifiedMemory ? "unified" : "discrete", (int)hdrFormat, (int)depthFormat,
         (int)shadowFormat);
  return true;
}

bool GfxDevice::pickPhysicalDevice(const GfxConfig& cfg, std::string* error) {
  uint32_t n = 0;
  vkEnumeratePhysicalDevices(instance_, &n, nullptr);
  if (n == 0) {
    if (error) *error = "No Vulkan capable GPU was found (vkEnumeratePhysicalDevices returned 0).";
    return false;
  }
  std::vector<VkPhysicalDevice> devs(n);
  vkEnumeratePhysicalDevices(instance_, &n, devs.data());
  int best = -1, bestScore = -1;
  int forced = cfg.gpuIndex;
  if (const char* e = getenv("OB_GPU")) forced = atoi(e);
  for (uint32_t i = 0; i < n; i++) {
    VkPhysicalDeviceProperties p;
    vkGetPhysicalDeviceProperties(devs[i], &p);
    uint32_t qn = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(devs[i], &qn, nullptr);
    std::vector<VkQueueFamilyProperties> qf(qn);
    vkGetPhysicalDeviceQueueFamilyProperties(devs[i], &qn, qf.data());
    bool gfx = false;
    for (auto& q : qf)
      if (q.queueFlags & VK_QUEUE_GRAPHICS_BIT) gfx = true;
    int score = 0;
    switch (p.deviceType) {
      case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: score = 400; break;
      case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: score = 300; break;
      case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: score = 200; break;
      case VK_PHYSICAL_DEVICE_TYPE_CPU: score = 100; break;
      default: score = 50; break;
    }
    OB_LOG("  GPU %u: %s (%s, %s)%s", i, p.deviceName, gpuVendorName(p.vendorID),
           p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? "discrete" : (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? "integrated" : "other"),
           gfx ? "" : " [no graphics queue]");
    if (!gfx) continue;
    if (forced == (int)i) {
      best = (int)i;
      bestScore = 100000;
      continue;
    }
    if (score > bestScore) {
      bestScore = score;
      best = (int)i;
    }
  }
  if (best < 0) {
    if (error) *error = "No Vulkan device with a graphics queue was found.";
    return false;
  }
  phys_ = devs[best];
  vkGetPhysicalDeviceProperties(phys_, &props_);
  vkGetPhysicalDeviceMemoryProperties(phys_, &memProps_);
  uint32_t qn = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(phys_, &qn, nullptr);
  std::vector<VkQueueFamilyProperties> qf(qn);
  vkGetPhysicalDeviceQueueFamilyProperties(phys_, &qn, qf.data());
  queueFamily_ = 0;
  for (uint32_t i = 0; i < qn; i++)
    if ((qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT)) {
      queueFamily_ = i;
      goto found;
    }
  for (uint32_t i = 0; i < qn; i++)
    if (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
      queueFamily_ = i;
      break;
    }
found:
  gpu_.name = props_.deviceName;
  gpu_.vendorId = props_.vendorID;
  gpu_.deviceId = props_.deviceID;
  gpu_.vendor = gpuVendorName(props_.vendorID);
  gpu_.apiVersion = props_.apiVersion;
  gpu_.driverVersion = props_.driverVersion;
  gpu_.type = props_.deviceType;
  gpu_.timestampPeriodNs = props_.limits.timestampPeriod;
  gpu_.maxImageDim2D = props_.limits.maxImageDimension2D;
  gpu_.maxPerStageStorageBuffers = props_.limits.maxPerStageDescriptorStorageBuffers;
  gpu_.maxSamplerAnisotropy = (u32)props_.limits.maxSamplerAnisotropy;
  for (uint32_t i = 0; i < memProps_.memoryHeapCount; i++) {
    if (memProps_.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) gpu_.deviceLocalBytes += memProps_.memoryHeaps[i].size;
    else gpu_.hostVisibleBytes += memProps_.memoryHeaps[i].size;
  }
  // unified memory: a host visible + device local type living in a large heap
  gpu_.unifiedMemory = props_.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU || props_.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
  for (uint32_t i = 0; i < memProps_.memoryTypeCount; i++) {
    auto f = memProps_.memoryTypes[i].propertyFlags;
    if ((f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) && (f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) &&
        memProps_.memoryHeaps[memProps_.memoryTypes[i].heapIndex].size >= (1ull << 30))
      gpu_.unifiedMemory = true;  // integrated GPU or Resizable-BAR
  }
  return true;
}

bool GfxDevice::formatSupports(VkFormat f, VkFormatFeatureFlags features, bool optimal) const {
  VkFormatProperties fp;
  vkGetPhysicalDeviceFormatProperties(phys_, f, &fp);
  VkFormatFeatureFlags have = optimal ? fp.optimalTilingFeatures : fp.linearTilingFeatures;
  return (have & features) == features;
}

void GfxDevice::queryFormats() {
  const VkFormatFeatureFlags hdrFeat = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT |
                                       VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
  // The same format is chosen on every vendor so that the workload (and bandwidth) is identical.
  if (formatSupports(VK_FORMAT_B10G11R11_UFLOAT_PACK32, hdrFeat)) hdrFormat = VK_FORMAT_B10G11R11_UFLOAT_PACK32;
  else if (formatSupports(VK_FORMAT_R16G16B16A16_SFLOAT, hdrFeat)) hdrFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
  else hdrFormat = VK_FORMAT_R8G8B8A8_UNORM;
  const VkFormatFeatureFlags depthFeat = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
  if (formatSupports(VK_FORMAT_D32_SFLOAT, depthFeat)) depthFormat = VK_FORMAT_D32_SFLOAT;
  else if (formatSupports(VK_FORMAT_D32_SFLOAT_S8_UINT, depthFeat)) depthFormat = VK_FORMAT_D32_SFLOAT_S8_UINT;
  else depthFormat = VK_FORMAT_D24_UNORM_S8_UINT;
  if (formatSupports(VK_FORMAT_D16_UNORM, depthFeat)) shadowFormat = VK_FORMAT_D16_UNORM;
  else shadowFormat = depthFormat;
  shadowLinearFilter = formatSupports(shadowFormat, VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT);
}

u32 GfxDevice::findMemoryType(u32 typeBits, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred) const {
  for (u32 i = 0; i < memProps_.memoryTypeCount; i++)
    if ((typeBits & (1u << i)) && (memProps_.memoryTypes[i].propertyFlags & (required | preferred)) == (required | preferred)) return i;
  for (u32 i = 0; i < memProps_.memoryTypeCount; i++)
    if ((typeBits & (1u << i)) && (memProps_.memoryTypes[i].propertyFlags & required) == required) return i;
  return 0xffffffffu;
}

void GfxDevice::allocateFor(const VkMemoryRequirements& req, MemUsage mu, VkDeviceMemory* mem, bool* mappable) {
  // build a ranked candidate list of memory types
  struct Cand {
    u32 type;
    int score;
  };
  std::vector<Cand> cands;
  for (u32 i = 0; i < memProps_.memoryTypeCount; i++) {
    if (!(req.memoryTypeBits & (1u << i))) continue;
    VkMemoryPropertyFlags f = memProps_.memoryTypes[i].propertyFlags;
    int score = -1;
    bool dl = (f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0, hv = (f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0;
    bool hc = (f & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0, hch = (f & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) != 0;
    if (mu == MemUsage::GpuOnly) {
      if (!dl) continue;
      score = 10 + (hv ? 0 : 5);  // prefer pure device local
    } else if (mu == MemUsage::Upload) {
      if (!hv || !hc) continue;
      score = 10;
      if (gpu_.unifiedMemory && dl) score += 5;
      if (!gpu_.unifiedMemory && !dl) score += 5;  // keep scarce BAR memory free on discrete GPUs without resizable BAR
      if (hch) score -= 3;                         // write-combined (uncached) is best for CPU writes
    } else {
      if (!hv) continue;
      score = 10 + (hch ? 5 : 0) + (hc ? 2 : 0) + (dl ? 0 : 1);
    }
    cands.push_back({i, score});
  }
  std::stable_sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.score > b.score; });
  for (auto& c : cands) {
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = c.type;
    VkResult r = vkAllocateMemory(dev_, &ai, nullptr, mem);
    if (r == VK_SUCCESS) {
      *mappable = (memProps_.memoryTypes[c.type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0;
      return;
    }
  }
  fatal("Out of GPU memory (requested %llu bytes, usage %d)", (unsigned long long)req.size, (int)mu);
}

Buffer GfxDevice::createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, MemUsage mu) {
  Buffer b;
  b.size = size;
  VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bi.size = size;
  bi.usage = usage;
  bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  VK_CHECK(vkCreateBuffer(dev_, &bi, nullptr, &b.buffer));
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(dev_, b.buffer, &req);
  bool mappable = false;
  allocateFor(req, mu, &b.memory, &mappable);
  VK_CHECK(vkBindBufferMemory(dev_, b.buffer, b.memory, 0));
  if (mu != MemUsage::GpuOnly && mappable) {
    void* p = nullptr;
    VK_CHECK(vkMapMemory(dev_, b.memory, 0, VK_WHOLE_SIZE, 0, &p));
    b.mapped = (u8*)p;
  }
  return b;
}

void GfxDevice::destroyBuffer(Buffer& b) {
  if (b.buffer) vkDestroyBuffer(dev_, b.buffer, nullptr);
  if (b.memory) {
    if (b.mapped) vkUnmapMemory(dev_, b.memory);
    vkFreeMemory(dev_, b.memory, nullptr);
  }
  b = Buffer();
}

Image GfxDevice::createImage(u32 w, u32 h, VkFormat fmt, VkImageUsageFlags usage, u32 mips, u32 layers, VkImageAspectFlags aspect, bool) {
  Image im;
  im.width = w;
  im.height = h;
  im.format = fmt;
  im.mips = mips;
  im.layers = layers;
  im.aspect = aspect;
  VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  ii.imageType = VK_IMAGE_TYPE_2D;
  ii.format = fmt;
  ii.extent = {w, h, 1};
  ii.mipLevels = mips;
  ii.arrayLayers = layers;
  ii.samples = VK_SAMPLE_COUNT_1_BIT;
  ii.tiling = VK_IMAGE_TILING_OPTIMAL;
  ii.usage = usage;
  ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  VK_CHECK(vkCreateImage(dev_, &ii, nullptr, &im.image));
  VkMemoryRequirements req;
  vkGetImageMemoryRequirements(dev_, im.image, &req);
  bool mappable;
  allocateFor(req, MemUsage::GpuOnly, &im.memory, &mappable);
  VK_CHECK(vkBindImageMemory(dev_, im.image, im.memory, 0));
  if (usage & (VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
               VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT)) {
    im.view = createView(im, layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D, 0, mips, 0, layers, aspect);
  }
  return im;
}

VkImageView GfxDevice::createView(const Image& img, VkImageViewType type, u32 baseMip, u32 mipCount, u32 baseLayer, u32 layerCount,
                                  VkImageAspectFlags aspect) {
  VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  vi.image = img.image;
  vi.viewType = type;
  vi.format = img.format;
  vi.components = {VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY};
  vi.subresourceRange = {aspect, baseMip, mipCount, baseLayer, layerCount};
  VkImageView v;
  VK_CHECK(vkCreateImageView(dev_, &vi, nullptr, &v));
  return v;
}

void GfxDevice::destroyImage(Image& i) {
  if (i.view) vkDestroyImageView(dev_, i.view, nullptr);
  if (i.image) vkDestroyImage(dev_, i.image, nullptr);
  if (i.memory) vkFreeMemory(dev_, i.memory, nullptr);
  i = Image();
}

VkSampler GfxDevice::createSampler(VkFilter mag, VkFilter min, VkSamplerMipmapMode mip, VkSamplerAddressMode addr, float anisotropy, bool compare,
                                   float maxLod) {
  VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  si.magFilter = mag;
  si.minFilter = min;
  si.mipmapMode = mip;
  si.addressModeU = si.addressModeV = si.addressModeW = addr;
  si.anisotropyEnable = (anisotropy > 1.f && supportsAnisotropy) ? VK_TRUE : VK_FALSE;
  si.maxAnisotropy = anisotropy > 1.f ? std::min(anisotropy, props_.limits.maxSamplerAnisotropy) : 1.f;
  si.compareEnable = compare ? VK_TRUE : VK_FALSE;
  si.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
  si.minLod = 0.f;
  si.maxLod = maxLod;
  si.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
  VkSampler s;
  VK_CHECK(vkCreateSampler(dev_, &si, nullptr, &s));
  return s;
}

VkCommandBuffer GfxDevice::beginOneShot() {
  VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  ai.commandPool = oneShotPool_;
  ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  ai.commandBufferCount = 1;
  VkCommandBuffer cb;
  VK_CHECK(vkAllocateCommandBuffers(dev_, &ai, &cb));
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  VK_CHECK(vkBeginCommandBuffer(cb, &bi));
  return cb;
}

void GfxDevice::endOneShot(VkCommandBuffer cb) {
  VK_CHECK(vkEndCommandBuffer(cb));
  VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  VkFence fence;
  VK_CHECK(vkCreateFence(dev_, &fi, nullptr, &fence));
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1;
  si.pCommandBuffers = &cb;
  VK_CHECK(vkQueueSubmit(queue_, 1, &si, fence));
  VK_CHECK(vkWaitForFences(dev_, 1, &fence, VK_TRUE, ~0ull));
  vkDestroyFence(dev_, fence, nullptr);
  vkFreeCommandBuffers(dev_, oneShotPool_, 1, &cb);
}

void GfxDevice::uploadBuffer(Buffer& dst, VkDeviceSize dstOffset, const void* data, VkDeviceSize size) {
  if (size == 0) return;
  const VkDeviceSize chunk = 32ull << 20;
  for (VkDeviceSize off = 0; off < size; off += chunk) {
    VkDeviceSize n = std::min(chunk, size - off);
    Buffer stage = createBuffer(n, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, MemUsage::Upload);
    std::memcpy(stage.mapped, (const u8*)data + off, (size_t)n);
    VkCommandBuffer cb = beginOneShot();
    VkBufferCopy bc{0, dstOffset + off, n};
    vkCmdCopyBuffer(cb, stage.buffer, dst.buffer, 1, &bc);
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_UNIFORM_READ_BIT;
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
    endOneShot(cb);
    destroyBuffer(stage);
  }
}

void GfxDevice::uploadTexture(Image& img, const std::vector<TexRegion>& regions) {
  size_t total = 0;
  for (auto& r : regions) total += (r.bytes + 15) & ~(size_t)15;
  Buffer stage = createBuffer(total, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, MemUsage::Upload);
  std::vector<VkBufferImageCopy> copies;
  size_t off = 0;
  for (auto& r : regions) {
    std::memcpy(stage.mapped + off, r.data, r.bytes);
    VkBufferImageCopy c{};
    c.bufferOffset = off;
    c.imageSubresource = {img.aspect, r.mip, r.layer, 1};
    c.imageExtent = {r.w, r.h, 1};
    copies.push_back(c);
    off += (r.bytes + 15) & ~(size_t)15;
  }
  VkCommandBuffer cb = beginOneShot();
  VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = img.image;
  b.subresourceRange = {img.aspect, 0, img.mips, 0, img.layers};
  b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  b.srcAccessMask = 0;
  b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
  vkCmdCopyBufferToImage(cb, stage.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, (u32)copies.size(), copies.data());
  b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
  vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, 0, 0,
                       nullptr, 0, nullptr, 1, &b);
  endOneShot(cb);
  destroyBuffer(stage);
}

VkShaderModule GfxDevice::createShader(const u32* code, size_t bytes) {
  VkShaderModuleCreateInfo si{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
  si.codeSize = bytes;
  si.pCode = code;
  VkShaderModule m;
  VK_CHECK(vkCreateShaderModule(dev_, &si, nullptr, &m));
  return m;
}

VkPipeline GfxDevice::createPipeline(const PipelineDesc& d) {
  VkShaderModule vs = createShader(d.vs, d.vsBytes);
  VkShaderModule fs = d.fs ? createShader(d.fs, d.fsBytes) : VK_NULL_HANDLE;
  VkPipelineShaderStageCreateInfo stages[2]{};
  stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  stages[0].module = vs;
  stages[0].pName = "main";
  u32 nstages = 1;
  if (fs) {
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fs;
    stages[1].pName = "main";
    nstages = 2;
  }
  VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  vi.vertexBindingDescriptionCount = (u32)d.bindings.size();
  vi.pVertexBindingDescriptions = d.bindings.data();
  vi.vertexAttributeDescriptionCount = (u32)d.attrs.size();
  vi.pVertexAttributeDescriptions = d.attrs.data();
  VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  ia.topology = d.topology;
  VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  vp.viewportCount = 1;
  vp.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  rs.polygonMode = VK_POLYGON_MODE_FILL;
  rs.cullMode = d.cull;
  rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  rs.depthBiasEnable = d.depthBias ? VK_TRUE : VK_FALSE;
  rs.lineWidth = 1.f;
  VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  ds.depthTestEnable = d.depthTest ? VK_TRUE : VK_FALSE;
  ds.depthWriteEnable = d.depthWrite ? VK_TRUE : VK_FALSE;
  ds.depthCompareOp = d.depthOp;
  VkPipelineColorBlendAttachmentState cba{};
  cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  switch (d.blend) {
    case BlendMode::None: cba.blendEnable = VK_FALSE; break;
    case BlendMode::Alpha:
      cba.blendEnable = VK_TRUE;
      cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
      cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
      cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
      cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
      break;
    case BlendMode::Additive:
      cba.blendEnable = VK_TRUE;
      cba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
      cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
      cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
      cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
      break;
    case BlendMode::Premultiplied:
      cba.blendEnable = VK_TRUE;
      cba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
      cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
      cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
      cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
      break;
  }
  cba.colorBlendOp = VK_BLEND_OP_ADD;
  cba.alphaBlendOp = VK_BLEND_OP_ADD;
  std::vector<VkPipelineColorBlendAttachmentState> cbas(d.colorAttachments, cba);
  VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  cb.attachmentCount = d.colorAttachments;
  cb.pAttachments = cbas.data();
  VkDynamicState dyn[3] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS};
  VkPipelineDynamicStateCreateInfo dsi{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dsi.dynamicStateCount = d.depthBias ? 3 : 2;
  dsi.pDynamicStates = dyn;
  VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  pi.stageCount = nstages;
  pi.pStages = stages;
  pi.pVertexInputState = &vi;
  pi.pInputAssemblyState = &ia;
  pi.pViewportState = &vp;
  pi.pRasterizationState = &rs;
  pi.pMultisampleState = &ms;
  pi.pDepthStencilState = &ds;
  pi.pColorBlendState = d.colorAttachments ? &cb : nullptr;
  pi.pDynamicState = &dsi;
  pi.layout = d.layout;
  pi.renderPass = d.renderPass;
  pi.subpass = 0;
  VkPipeline p;
  VkResult r = vkCreateGraphicsPipelines(dev_, pipelineCache_, 1, &pi, nullptr, &p);
  if (r != VK_SUCCESS) fatal("Pipeline creation failed (%s): %s", d.name, vkResultName(r));
  vkDestroyShaderModule(dev_, vs, nullptr);
  if (fs) vkDestroyShaderModule(dev_, fs, nullptr);
  return p;
}

std::vector<u8> GfxDevice::pipelineCacheData() const {
  size_t sz = 0;
  std::vector<u8> out;
  if (vkGetPipelineCacheData(dev_, pipelineCache_, &sz, nullptr) == VK_SUCCESS && sz > 0) {
    out.resize(sz);
    if (vkGetPipelineCacheData(dev_, pipelineCache_, &sz, out.data()) != VK_SUCCESS) out.clear();
  }
  return out;
}

void GfxDevice::loadPipelineCache(const void* data, size_t size) {
  if (!data || size == 0) return;
  VkPipelineCache pc;
  VkPipelineCacheCreateInfo pci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
  pci.initialDataSize = size;
  pci.pInitialData = data;
  if (vkCreatePipelineCache(dev_, &pci, nullptr, &pc) == VK_SUCCESS) {
    vkDestroyPipelineCache(dev_, pipelineCache_, nullptr);
    pipelineCache_ = pc;
  }
}

// ------------------------------------------------------------------------------------------------------------------
bool GfxDevice::createSurface(const NativeWindow& w, std::string* error) {
  destroySurface();
  if (!haveSurfaceExt_) {
    if (error) *error = "Instance has no surface extension";
    return false;
  }
  VkResult r = VK_ERROR_EXTENSION_NOT_PRESENT;
#if defined(OB_WINDOWS)
  VkWin32SurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
  ci.hinstance = (HINSTANCE)w.handle0;
  ci.hwnd = (HWND)w.handle1;
  r = vkCreateWin32SurfaceKHR(instance_, &ci, nullptr, &surface_);
#elif defined(OB_ANDROID)
  VkAndroidSurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
  ci.window = (ANativeWindow*)w.handle0;
  r = vkCreateAndroidSurfaceKHR(instance_, &ci, nullptr, &surface_);
#elif defined(OB_LINUX) && defined(OB_ENABLE_XCB)
  VkXcbSurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_XCB_SURFACE_CREATE_INFO_KHR};
  ci.connection = (xcb_connection_t*)w.handle0;
  ci.window = (xcb_window_t)w.handle2;
  r = vkCreateXcbSurfaceKHR(instance_, &ci, nullptr, &surface_);
#else
  (void)w;
#endif
  if (r != VK_SUCCESS) {
    surface_ = VK_NULL_HANDLE;
    if (error) *error = std::string("Surface creation failed: ") + vkResultName(r);
    return false;
  }
  VkBool32 sup = VK_FALSE;
  vkGetPhysicalDeviceSurfaceSupportKHR(phys_, queueFamily_, surface_, &sup);
  presentOk_ = sup == VK_TRUE;
  if (!presentOk_) {
    if (error) *error = "The selected GPU queue cannot present to this window.";
    return false;
  }
  return true;
}

void GfxDevice::destroySurface() {
  destroySwapchain();
  if (surface_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
  surface_ = VK_NULL_HANDLE;
  presentOk_ = false;
}

bool GfxDevice::createSwapchain(u32 reqW, u32 reqH, std::string* error) {
  if (!surface_ || !haveSwapchainExt_) {
    if (error) *error = "No surface/swapchain support";
    return false;
  }
  vkDeviceWaitIdle(dev_);
  VkSurfaceCapabilitiesKHR caps;
  VK_CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys_, surface_, &caps));
  VkExtent2D ext = caps.currentExtent;
  if (ext.width == 0xFFFFFFFFu) {
    ext.width = clampi((int)reqW, (int)caps.minImageExtent.width, (int)caps.maxImageExtent.width);
    ext.height = clampi((int)reqH, (int)caps.minImageExtent.height, (int)caps.maxImageExtent.height);
  }
  if (ext.width == 0 || ext.height == 0) {
    if (error) *error = "Surface has zero size (window minimised)";
    return false;
  }
  u32 fn = 0;
  vkGetPhysicalDeviceSurfaceFormatsKHR(phys_, surface_, &fn, nullptr);
  std::vector<VkSurfaceFormatKHR> fmts(fn);
  vkGetPhysicalDeviceSurfaceFormatsKHR(phys_, surface_, &fn, fmts.data());
  VkSurfaceFormatKHR chosen = fmts.empty() ? VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR} : fmts[0];
  bool found = false;
  for (VkFormat want : {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM}) {
    for (auto& f : fmts)
      if (f.format == want && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
        chosen = f;
        found = true;
        break;
      }
    if (found) break;
  }
  u32 imageCount = caps.minImageCount + 1;
  if (imageCount < 3) imageCount = 3;
  if (caps.maxImageCount > 0 && imageCount > caps.maxImageCount) imageCount = caps.maxImageCount;
  VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
  if (!(caps.supportedCompositeAlpha & alpha)) {
    for (VkCompositeAlphaFlagBitsKHR a : {VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR})
      if (caps.supportedCompositeAlpha & a) {
        alpha = a;
        break;
      }
  }
  VkSwapchainKHR old = swapchain_;
  VkSwapchainCreateInfoKHR sci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
  sci.surface = surface_;
  sci.minImageCount = imageCount;
  sci.imageFormat = chosen.format;
  sci.imageColorSpace = chosen.colorSpace;
  sci.imageExtent = ext;
  sci.imageArrayLayers = 1;
  sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  // IDENTITY lets the compositor handle device rotation (works everywhere, very small cost, no orientation bugs).
  sci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
  sci.compositeAlpha = alpha;
  sci.presentMode = VK_PRESENT_MODE_FIFO_KHR;  // always available; the preview uses non-blocking acquire so it never throttles the benchmark
  sci.clipped = VK_TRUE;
  sci.oldSwapchain = old;
  VkSwapchainKHR sc = VK_NULL_HANDLE;
  VkResult r = vkCreateSwapchainKHR(dev_, &sci, nullptr, &sc);
  for (auto v : swapViews_) vkDestroyImageView(dev_, v, nullptr);
  swapViews_.clear();
  swapImages_.clear();
  if (old) vkDestroySwapchainKHR(dev_, old, nullptr);
  swapchain_ = VK_NULL_HANDLE;
  if (r != VK_SUCCESS) {
    if (error) *error = std::string("vkCreateSwapchainKHR failed: ") + vkResultName(r);
    return false;
  }
  swapchain_ = sc;
  swapFormat_ = chosen.format;
  swapExtent_ = ext;
  preRotation_ = 0;
  u32 cnt = 0;
  vkGetSwapchainImagesKHR(dev_, swapchain_, &cnt, nullptr);
  swapImages_.resize(cnt);
  vkGetSwapchainImagesKHR(dev_, swapchain_, &cnt, swapImages_.data());
  for (u32 i = 0; i < cnt; i++) {
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = swapImages_[i];
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = swapFormat_;
    vi.components = {VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY};
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView v;
    VK_CHECK(vkCreateImageView(dev_, &vi, nullptr, &v));
    swapViews_.push_back(v);
  }
  OB_LOG("Swapchain: %ux%u, %u images, format %d", ext.width, ext.height, cnt, (int)swapFormat_);
  return true;
}

void GfxDevice::destroySwapchain() {
  if (!dev_) return;
  if (swapchain_ || !swapViews_.empty()) vkDeviceWaitIdle(dev_);
  for (auto v : swapViews_) vkDestroyImageView(dev_, v, nullptr);
  swapViews_.clear();
  swapImages_.clear();
  if (swapchain_) vkDestroySwapchainKHR(dev_, swapchain_, nullptr);
  swapchain_ = VK_NULL_HANDLE;
}

void GfxDevice::shutdown() {
  if (dev_) {
    vkDeviceWaitIdle(dev_);
    destroySurface();
    if (pipelineCache_) vkDestroyPipelineCache(dev_, pipelineCache_, nullptr);
    if (descPool_) vkDestroyDescriptorPool(dev_, descPool_, nullptr);
    if (oneShotPool_) vkDestroyCommandPool(dev_, oneShotPool_, nullptr);
    vkDestroyDevice(dev_, nullptr);
  }
  if (instance_) {
    if (messenger_ && vkDestroyDebugUtilsMessengerEXT) vkDestroyDebugUtilsMessengerEXT(instance_, messenger_, nullptr);
    vkDestroyInstance(instance_, nullptr);
  }
  dev_ = VK_NULL_HANDLE;
  instance_ = VK_NULL_HANDLE;
}

}  // namespace ob
