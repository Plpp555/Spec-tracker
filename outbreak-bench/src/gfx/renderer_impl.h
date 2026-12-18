// Outbreak Bench - renderer internals (shared by renderer.cpp and renderer_frame.cpp)
#pragma once

#include <atomic>
#include <cstring>

#include "gfx/renderer.h"

namespace ob {

constexpr u32 kFramesInFlight = 2;
constexpr u32 kMaxBloomLevels = 6;
constexpr u32 kTimestampCount = 8;

struct DrawRun {
  u32 mesh, lod;
  u32 firstInstance, count;
};

struct PassLists {  // visible instances of one pass (main view or one shadow cascade)
  std::vector<u32> order;      // instance indices sorted by (mesh, lod)
  std::vector<u32> lodOf;      // lod per entry of order
  std::vector<DrawRun> runs;
  u32 count = 0;
  u64 triangles = 0;
};

struct ChunkDraw {
  u32 first, count;
};

struct Cascade {
  Mat4 viewProj;
  Frustum frustum;
  float splitEnd = 0;
  float radius = 0;
};

struct Slot {
  VkCommandPool pool = VK_NULL_HANDLE;
  VkCommandBuffer cb = VK_NULL_HANDLE;         // 3D + post
  VkCommandBuffer cbPresent = VK_NULL_HANDLE;  // presentation (waits for the swapchain image)
  VkFence fence = VK_NULL_HANDLE;
  VkSemaphore acquireSem = VK_NULL_HANDLE;
  VkQueryPool queries = VK_NULL_HANDLE;
  bool submitted = false;
  bool timestampsWritten = false;
  bool presentRecorded = false;
  bool shadowInit = false, dofInit = false;
  std::vector<u32> clusterCpu;

  Buffer ubo, lights, cluster, bones, arena;
  Image shadow;
  VkImageView shadowLayerView[kShadowCascades] = {};
  VkFramebuffer fbShadow[kShadowCascades] = {};
  Image hdr, depth;
  VkImageView depthSampleView = VK_NULL_HANDLE;
  VkImageView depthAttachView = VK_NULL_HANDLE;
  VkFramebuffer fbMain = VK_NULL_HANDLE;
  Image bloom[kMaxBloomLevels];
  VkFramebuffer fbBloom[kMaxBloomLevels] = {};
  Image dof;
  VkFramebuffer fbDof = VK_NULL_HANDLE;
  Image ldrA, ldrB;  // composite -> ldrA, fxaa -> ldrB
  VkFramebuffer fbLdrA = VK_NULL_HANDLE, fbLdrB = VK_NULL_HANDLE;
  Image presentOff;  // headless presentation target
  VkFramebuffer fbPresentOff = VK_NULL_HANDLE;

  VkDescriptorSet scene = VK_NULL_HANDLE;
  VkDescriptorSet setBloomDown[kMaxBloomLevels] = {};
  VkDescriptorSet setBloomUp[kMaxBloomLevels] = {};
  VkDescriptorSet setDof = VK_NULL_HANDLE;
  VkDescriptorSet setComposite = VK_NULL_HANDLE;
  VkDescriptorSet setFxaa = VK_NULL_HANDLE;
  VkDescriptorSet setPresent = VK_NULL_HANDLE;

  // CPU side per-frame scratch
  PassLists lists[1 + kShadowCascades];
  std::vector<ChunkDraw> chunkDraws[1 + kShadowCascades];
  u64 shadowTriangles = 0;
  u32 arenaOffInst[1 + kShadowCascades] = {};
  u32 arenaOffAlpha = 0, arenaOffAdd = 0, arenaOffLines = 0, arenaOffCones = 0, arenaOffUi = 0;
  u32 nAlpha = 0, nAdd = 0, nLines = 0, nCones = 0, nUi = 0;
  u32 rainCount = 0;
  bool shotPending = false;
};

struct ShotRequest {
  std::string path;
  bool presentTarget = false;
};

struct Renderer::Impl {
  GfxDevice* gfx = nullptr;
  VkDevice dev = VK_NULL_HANDLE;
  u32 W = 0, H = 0;
  u32 gx = 0, gy = 0, gz = kClusterZ;

  // layouts
  VkDescriptorSetLayout sceneLayout = VK_NULL_HANDLE, postLayout = VK_NULL_HANDLE;
  VkPipelineLayout pipeLayout = VK_NULL_HANDLE;

  // render passes
  VkRenderPass rpShadow = VK_NULL_HANDLE, rpMain = VK_NULL_HANDLE, rpHdr = VK_NULL_HANDLE, rpHdrLoad = VK_NULL_HANDLE, rpLdr = VK_NULL_HANDLE;
  VkRenderPass rpPresentSwap = VK_NULL_HANDLE, rpPresentOff = VK_NULL_HANDLE;
  VkFormat presentFormat = VK_FORMAT_UNDEFINED;

  // samplers
  VkSampler samLinear = VK_NULL_HANDLE, samNearest = VK_NULL_HANDLE, samShadow = VK_NULL_HANDLE, samRepeat = VK_NULL_HANDLE,
            samAniso = VK_NULL_HANDLE, samAtlas = VK_NULL_HANDLE;

  // pipelines
  VkPipeline pShadowStatic = VK_NULL_HANDLE, pShadowSkinned = VK_NULL_HANDLE, pSky = VK_NULL_HANDLE, pStatic = VK_NULL_HANDLE,
             pSkinned = VK_NULL_HANDLE, pParticleAlpha = VK_NULL_HANDLE, pParticleAdd = VK_NULL_HANDLE, pLines = VK_NULL_HANDLE,
             pRain = VK_NULL_HANDLE, pCone = VK_NULL_HANDLE, pBloomDown = VK_NULL_HANDLE, pBloomUp = VK_NULL_HANDLE, pDof = VK_NULL_HANDLE,
             pComposite = VK_NULL_HANDLE, pFxaa = VK_NULL_HANDLE, pPresentSwap = VK_NULL_HANDLE, pUiSwap = VK_NULL_HANDLE,
             pPresentOff = VK_NULL_HANDLE, pUiOff = VK_NULL_HANDLE;

  // geometry
  Buffer vbSkin, ibSkin;
  Buffer vbStatic, ibStatic;
  Buffer vbCone, ibCone;
  u32 coneIndexCount = 0;
  std::vector<StaticChunk> chunks;
  bool haveSkin = false, haveStatic = false;

  // textures
  Image texNoise, texSign, texParticles, texFont;
  VkDescriptorSet setFont = VK_NULL_HANDLE;
  bool texturesReady = false;

  // frame slots
  Slot slots[kFramesInFlight];
  u32 frameCounter = 0;
  int bloomLevels = 5;
  u32 bloomW[kMaxBloomLevels] = {}, bloomH[kMaxBloomLevels] = {};
  u32 dofW = 0, dofH = 0;

  // swapchain presentation
  std::vector<VkFramebuffer> swapFbs;
  std::vector<VkSemaphore> renderDone;
  bool windowAttached = false;
  bool needResize = false;
  bool swapIsSrgb = false;
  u32 windowW = 0, windowH = 0;
  NativeWindow nativeWindow;

  // misc state
  Mat4 prevViewProj;
  bool havePrev = false;
  std::vector<ShotRequest> shots;
  Buffer readback;
  u32 shotSlot = 0;
  Cascade cascades[kShadowCascades];
  float cascadeSplitsView[4] = {};
  std::vector<u8> scratch;
  std::vector<ParticleGPU> sortScratch;
  std::vector<u32> sortKeys;
  std::vector<u32> sortIdx;

  // cluster binning scratch
  struct LightView {
    float x, y, z, r;  // view space position and radius
    int tx0, tx1, ty0, ty1, z0, z1;
    bool valid;
  };
  u32 stats_activeLights = 0;
  std::vector<LightView> lightViews;
  std::vector<u32> zLights[kClusterZ];
  std::vector<float> clusterBox;  // 6 floats per cluster: min xyz, max xyz (view space, y up)
};

}  // namespace ob
