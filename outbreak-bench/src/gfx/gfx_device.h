// Outbreak Bench - Vulkan device layer: instance/device, memory, buffers, images, pipelines, swapchain.
// Only core Vulkan 1.0 features are required (plus VK_KHR_swapchain for windowed runs), identical on every vendor.
#pragma once

#include "gfx/vk_loader.h"

namespace ob {

struct GfxConfig {
  bool validation = false;
  bool wantSurface = true;  // request VK_KHR_surface + platform surface extension when available
  int gpuIndex = -1;        // -1 = automatic (discrete > integrated > virtual > cpu)
  std::string appName = "OutbreakBench";
};

struct GpuInfo {
  std::string name;
  std::string vendor;
  std::string driverName;  // from VK_KHR_driver_properties when available
  std::string driverInfo;
  u32 vendorId = 0, deviceId = 0, apiVersion = 0, driverVersion = 0;
  VkPhysicalDeviceType type = VK_PHYSICAL_DEVICE_TYPE_OTHER;
  u64 deviceLocalBytes = 0;
  u64 hostVisibleBytes = 0;
  bool unifiedMemory = false;
  float timestampPeriodNs = 0.f;
  u32 maxImageDim2D = 0;
  u32 maxPerStageStorageBuffers = 0;
  u32 maxSamplerAnisotropy = 0;
  std::string apiString() const;
  std::string driverString() const;
};

struct Buffer {
  VkBuffer buffer = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  VkDeviceSize size = 0;
  u8* mapped = nullptr;
};

struct Image {
  VkImage image = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  VkImageView view = VK_NULL_HANDLE;       // full view (all layers/mips)
  VkFormat format = VK_FORMAT_UNDEFINED;
  u32 width = 0, height = 0, layers = 1, mips = 1;
  VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
};

enum class MemUsage { GpuOnly, Upload, Readback };

struct NativeWindow {
  void* handle0 = nullptr;  // Win32: HINSTANCE | Android: ANativeWindow* | XCB: xcb_connection_t*
  void* handle1 = nullptr;  // Win32: HWND
  u64 handle2 = 0;          // XCB: window id
};

enum class BlendMode { None, Alpha, Additive, Premultiplied };

struct PipelineDesc {
  const u32* vs = nullptr;
  size_t vsBytes = 0;
  const u32* fs = nullptr;  // may be null (depth only)
  size_t fsBytes = 0;
  VkPipelineLayout layout = VK_NULL_HANDLE;
  VkRenderPass renderPass = VK_NULL_HANDLE;
  std::vector<VkVertexInputBindingDescription> bindings;
  std::vector<VkVertexInputAttributeDescription> attrs;
  VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkCullModeFlags cull = VK_CULL_MODE_BACK_BIT;
  bool depthTest = false;
  bool depthWrite = false;
  VkCompareOp depthOp = VK_COMPARE_OP_GREATER_OR_EQUAL;  // reversed-Z by default
  bool depthBias = false;                                // enables the dynamic depth-bias state
  BlendMode blend = BlendMode::None;
  u32 colorAttachments = 1;
  const char* name = "";
};

class GfxDevice {
 public:
  bool init(const GfxConfig& cfg, std::string* error);
  void shutdown();

  // ---- surface / swapchain (windowed mode) -----------------------------------------------------------------
  bool createSurface(const NativeWindow& w, std::string* error);
  void destroySurface();
  bool hasSurface() const { return surface_ != VK_NULL_HANDLE; }
  // Creates (or recreates) the swapchain. reqW/reqH is the desired size in pixels (ignored when the surface dictates it).
  bool createSwapchain(u32 reqW, u32 reqH, std::string* error);
  void destroySwapchain();
  bool hasSwapchain() const { return swapchain_ != VK_NULL_HANDLE; }
  VkSwapchainKHR swapchain() const { return swapchain_; }
  VkFormat swapchainFormat() const { return swapFormat_; }
  VkExtent2D swapchainExtent() const { return swapExtent_; }  // physical (possibly pre-rotated) size
  u32 swapchainImageCount() const { return (u32)swapImages_.size(); }
  VkImage swapchainImage(u32 i) const { return swapImages_[i]; }
  VkImageView swapchainView(u32 i) const { return swapViews_[i]; }
  // 0, 90, 180, 270: the rotation the application must apply when rendering (Android pre-rotation)
  u32 swapchainPreRotation() const { return preRotation_; }
  bool swapchainHasImmediateOrMailbox() const { return presentMailbox_; }

  // ---- memory / resources -------------------------------------------------------------------------------------
  Buffer createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, MemUsage mu);
  void destroyBuffer(Buffer& b);
  Image createImage(u32 w, u32 h, VkFormat fmt, VkImageUsageFlags usage, u32 mips = 1, u32 layers = 1,
                    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT, bool transient = false);
  void destroyImage(Image& i);
  VkImageView createView(const Image& img, VkImageViewType type, u32 baseMip, u32 mipCount, u32 baseLayer, u32 layerCount,
                         VkImageAspectFlags aspect);
  VkSampler createSampler(VkFilter mag, VkFilter min, VkSamplerMipmapMode mip, VkSamplerAddressMode addr, float anisotropy = 0.f,
                          bool compare = false, float maxLod = 16.f);

  // Synchronous uploads (load time only)
  void uploadBuffer(Buffer& dst, VkDeviceSize dstOffset, const void* data, VkDeviceSize size);
  struct TexRegion {
    u32 mip, layer, w, h;
    const void* data;
    size_t bytes;
  };
  // Uploads all regions and leaves the image in SHADER_READ_ONLY_OPTIMAL.
  void uploadTexture(Image& img, const std::vector<TexRegion>& regions);

  VkCommandBuffer beginOneShot();
  void endOneShot(VkCommandBuffer cb);

  VkShaderModule createShader(const u32* code, size_t bytes);
  VkPipeline createPipeline(const PipelineDesc& d);
  VkPipelineCache pipelineCache() const { return pipelineCache_; }
  // Persist the pipeline cache between runs (shorter start-up). Optional.
  std::vector<u8> pipelineCacheData() const;
  void loadPipelineCache(const void* data, size_t size);

  bool formatSupports(VkFormat f, VkFormatFeatureFlags features, bool optimal = true) const;

  // ---- accessors ------------------------------------------------------------------------------------------------
  VkInstance instance() const { return instance_; }
  VkPhysicalDevice physical() const { return phys_; }
  VkDevice device() const { return dev_; }
  VkQueue queue() const { return queue_; }
  u32 queueFamily() const { return queueFamily_; }
  VkDescriptorPool descriptorPool() const { return descPool_; }
  const GpuInfo& gpu() const { return gpu_; }
  const VkPhysicalDeviceProperties& props() const { return props_; }
  const VkPhysicalDeviceFeatures& features() const { return enabledFeatures_; }
  const VkPhysicalDeviceMemoryProperties& memProps() const { return memProps_; }
  bool presentSupported() const { return presentOk_; }

  // chosen render target formats (identical logic on every vendor)
  VkFormat hdrFormat = VK_FORMAT_B10G11R11_UFLOAT_PACK32;
  VkFormat depthFormat = VK_FORMAT_D32_SFLOAT;
  VkFormat shadowFormat = VK_FORMAT_D16_UNORM;
  VkFormat ldrFormat = VK_FORMAT_R8G8B8A8_UNORM;
  bool shadowLinearFilter = true;
  bool supportsAnisotropy = false;
  bool supportsDepthClamp = false;
  bool supportsPresentTimeout0 = true;

  // physical-device query helpers
  u32 findMemoryType(u32 typeBits, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred) const;

 private:
  bool pickPhysicalDevice(const GfxConfig& cfg, std::string* error);
  void queryFormats();
  void allocateFor(const VkMemoryRequirements& req, MemUsage mu, VkDeviceMemory* mem, bool* mappable);

  VkInstance instance_ = VK_NULL_HANDLE;
  VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
  VkPhysicalDevice phys_ = VK_NULL_HANDLE;
  VkDevice dev_ = VK_NULL_HANDLE;
  VkQueue queue_ = VK_NULL_HANDLE;
  u32 queueFamily_ = 0;
  VkSurfaceKHR surface_ = VK_NULL_HANDLE;
  VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
  VkFormat swapFormat_ = VK_FORMAT_UNDEFINED;
  VkExtent2D swapExtent_ = {0, 0};
  std::vector<VkImage> swapImages_;
  std::vector<VkImageView> swapViews_;
  u32 preRotation_ = 0;
  bool presentMailbox_ = false;
  bool presentOk_ = false;
  bool haveSurfaceExt_ = false;
  bool haveSwapchainExt_ = false;
  VkPhysicalDeviceProperties props_{};
  VkPhysicalDeviceFeatures enabledFeatures_{};
  VkPhysicalDeviceMemoryProperties memProps_{};
  GpuInfo gpu_;
  VkCommandPool oneShotPool_ = VK_NULL_HANDLE;
  VkDescriptorPool descPool_ = VK_NULL_HANDLE;
  VkPipelineCache pipelineCache_ = VK_NULL_HANDLE;
  bool wantSurface_ = true;
};

const char* gpuVendorName(u32 vendorId);

}  // namespace ob
