// Outbreak Bench - renderer: HDR clustered-forward pipeline with cascaded shadows and a cinematic post chain.
//
// All GPUs run exactly the same passes, formats and shaders (Vulkan 1.0 core features only), so score differences
// reflect hardware capability instead of vendor specific code paths.
#pragma once

#include <string>
#include <vector>

#include "core/jobs.h"
#include "gen/shaders_spv.h"
#include "gfx/gfx_device.h"
#include "gfx/gpu_types.h"

namespace ob {

// ------------------------------------------------------------------------------------------------------------------
// geometry description

struct SkinMeshData {
  std::vector<SkinVertex> verts;
  std::vector<u32> indices;
};

struct MeshRange {
  u32 firstIndex = 0;
  u32 indexCount = 0;
  i32 vertexOffset = 0;
};

struct MeshEntry {
  MeshRange lod[3];
  float lodDist[3] = {40.f, 120.f, 1e9f};  // lod i is used while distance < lodDist[i]
  u32 lodCount = 1;
  u32 boneCount = 1;
  Vec3 center;       // bind pose bound (local space)
  float radius = 1;  // local bound radius
  std::string name;
  u32 triangles[3] = {0, 0, 0};
};

struct StaticChunk {
  Vec3 mn, mx;
  u32 firstIndex = 0;
  u32 baseCount = 0;    // indices of the large structures (always drawn when visible)
  u32 detailCount = 0;  // small details (drawn only close to the camera), stored directly after the base indices
};

struct StaticSceneData {
  std::vector<StaticVertex> verts;
  std::vector<u32> indices;
  std::vector<StaticChunk> chunks;
};

// per-frame instanced draw (characters, vehicles, props)
struct DrawInstance {
  InstanceGPU gpu;
  u16 mesh = 0;
  u8 castShadow = 1;
  u8 pad = 0;
  Vec3 center;
  float radius = 1;
};

// ------------------------------------------------------------------------------------------------------------------
// per-frame description

struct CameraState {
  Vec3 pos{0, 10, 0};
  Vec3 forward{0, 0, 1};
  Vec3 up{0, 1, 0};
  float fovY = 0.5f;  // radians
  float nearZ = 0.1f;
};

struct Environment {
  Vec3 sunDir{0.3f, 0.8f, 0.3f};  // towards the light
  Vec3 sunColor{3, 3, 3};
  float shadowStrength = 1.f;
  float night = 0.f;
  Vec3 skyZenith{0.1f, 0.2f, 0.5f};
  Vec3 skyHorizon{0.5f, 0.6f, 0.7f};
  float stars = 0.f;
  float sunDisc = 0.f;
  Vec3 ambientSky{0.3f, 0.35f, 0.45f};
  Vec3 ambientGround{0.1f, 0.1f, 0.1f};
  float ambientScale = 1.f;
  Vec3 fogColor{0.5f, 0.55f, 0.6f};
  float fogDensity = 0.004f;
  float fogHeightFalloff = 0.05f;
  float fogBaseHeight = 0.f;
  float fogAniso = 0.4f;
  float fogStart = 0.f;
  float wetness = 0.f;
  float rain = 0.f;
  float exposure = 1.f;
  float flash = 0.f;
};

struct PostParams {
  float bloom = 0.3f;
  float bloomThreshold = 1.f;
  float vignette = 0.35f;
  float grain = 0.03f;
  float chroma = 0.004f;
  float contrast = 1.05f;
  float saturation = 1.f;
  float fade = 0.f;   // 0..1 fade to black
  float flash = 0.f;  // 0..1 white flash
  float focusDist = 20.f;
  float dofCoef = 0.f;  // 0 disables DOF (pixels of blur per unit of relative depth error)
  float dofMax = 24.f;  // maximum circle of confusion in pixels at full resolution
  float motionBlur = 0.f;
  float grade = 0.6f;  // teal/orange grade strength
};

class UiBatch;

struct FrameData {
  float time = 0.f;
  float dt = 1.f / 30.f;
  u32 frame = 0;
  bool cut = false;  // true on the first frame after a camera cut (disables motion blur history)
  CameraState cam;
  Environment env;
  PostParams post;
  const DrawInstance* instances = nullptr;
  u32 instanceCount = 0;
  const Mat34* bones = nullptr;
  u32 boneCount = 0;
  const ParticleGPU* partAlpha = nullptr;
  u32 partAlphaCount = 0;
  const ParticleGPU* partAdd = nullptr;
  u32 partAddCount = 0;
  const LineGPU* lines = nullptr;
  u32 lineCount = 0;
  const InstanceGPU* cones = nullptr;  // search light volumes (unit cone, apex at origin, base at z = 1)
  u32 coneCount = 0;
  const LightGPU* lights = nullptr;
  u32 lightCount = 0;
  const UiVertex* ui = nullptr;  // drawn into the presentation target (window resolution)
  u32 uiVertexCount = 0;
  bool uiOnly = false;           // skip the 3D passes entirely (loading screens, menus, results): only the UI is drawn
};

struct RenderConfig {
  u32 width = 1920, height = 804;  // internal resolution (2.39:1)
  u32 shadowSize = 2048;
  u32 maxInstances = 8192;
  u32 maxBones = 8192 * 18;  // total bones per frame
  u32 maxParticles = 65536;  // per blend mode
  u32 maxLines = 16384;
  u32 maxCones = 64;
  u32 maxUiVertices = 65536;
  u32 rainInstances = 6000;
  int bloomLevels = 5;
  float shadowFar = 160.f;
  bool shadows = true;
  bool dof = true;
  bool fxaa = true;
  bool motionBlur = true;
  u32 offscreenPresentW = 1280, offscreenPresentH = 720;  // headless presentation target
};

struct RenderStats {
  // CPU (ms) of the last frame
  double cpuCullMs = 0, cpuBinMs = 0, cpuUploadMs = 0, cpuRecordMs = 0, cpuSortMs = 0;
  // GPU (ms) of the last completed frame (2 frames behind)
  double gpuTotalMs = 0, gpuShadowMs = 0, gpuMainMs = 0, gpuPostMs = 0, gpuPresentMs = 0;
  bool gpuValid = false;
  u32 drawCalls = 0;
  u64 trianglesMain = 0, trianglesShadow = 0;
  u32 instancesVisible = 0, instancesShadow = 0;
  u32 chunksVisible = 0;
  u32 lightsActive = 0;
  u32 particles = 0;
  u32 lines = 0;
  bool presented = false;
};

class Renderer {
 public:
  bool init(GfxDevice* gfx, const RenderConfig& cfg, std::string* error);
  void shutdown();

  // ---- scene resources (load time) ----------------------------------------------------------------------------
  // Registers a mesh with up to three LODs. Returns the mesh id used by DrawInstance::mesh.
  u32 addSkinnedMesh(const char* name, const SkinMeshData* lods, u32 lodCount, const float* lodDist, u32 boneCount);
  void uploadSkinnedMeshes();
  const MeshEntry& mesh(u32 id) const { return meshes_[id]; }
  u32 meshCount() const { return (u32)meshes_.size(); }
  void setStaticScene(const StaticSceneData& s);
  // R8 font/UI atlas, RG8 sign atlas (mipmapped on the CPU by the renderer)
  void setFontAtlas(const u8* r8, u32 w, u32 h);
  void setSignAtlas(const u8* rg8, u32 w, u32 h);
  void setNoiseTexture(const u8* rgba, u32 w, u32 h);
  void setParticleAtlas(const u8* rgba, u32 w, u32 h);
  void finishResources();  // call once after all textures are set

  // ---- presentation ------------------------------------------------------------------------------------------
  bool attachWindow(const NativeWindow& w, u32 windowW, u32 windowH, std::string* error);
  void detachWindow();
  bool hasWindow() const { return windowAttached_; }
  void resizeWindow(u32 w, u32 h);
  u32 presentWidth() const { return presentW_; }
  u32 presentHeight() const { return presentH_; }

  // ---- frame ---------------------------------------------------------------------------------------------------
  // Records and submits one frame (blocks only when the GPU is more than two frames behind).
  void renderFrame(const FrameData& f);
  // Blocks until the GPU has finished all submitted work.
  void waitIdle();
  const RenderStats& stats() const { return stats_; }

  // Screenshot of the internal render target (3D view only) or of the presentation target (with UI, headless only).
  // The request is served by the next rendered frame (which then waits for the GPU and writes the PNG).
  void requestScreenshot(const std::string& path, bool presentTarget);

  const RenderConfig& config() const { return cfg_; }
  GfxDevice* gfx() { return gfx_; }
  double gpuTimestampPeriodMs() const { return tsPeriodMs_; }

  struct Impl;  // internals (renderer_impl.h)

 private:
  GfxDevice* gfx_ = nullptr;
  RenderConfig cfg_;
  RenderStats stats_;
  Impl* impl_ = nullptr;

  std::vector<MeshEntry> meshes_;
  std::vector<SkinVertex> pendingVerts_;
  std::vector<u32> pendingIndices_;
  bool windowAttached_ = false;
  u32 presentW_ = 0, presentH_ = 0;
  double tsPeriodMs_ = 0;
};

// writes an RGBA8 or RGB8 image (stored deflate, no external dependency)
bool writePng(const char* path, const u8* pixels, u32 w, u32 h, u32 channels);

}  // namespace ob
