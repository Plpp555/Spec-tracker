// Outbreak Bench - graphics test: the cinematic run.
//
// The film is a pure function of the frame number (fixed 1/30 s steps) and of a deterministic simulation, so every device
// renders exactly the same 3000+ images.  Frames are rendered as fast as the device can (no frame limiter; the presentation
// is decoupled, see Renderer::renderFrame), and the wall time of every frame is recorded.
#pragma once

#include <memory>

#include "assets/city.h"
#include "bench/presets.h"
#include "camera/director.h"
#include "gfx/renderer.h"
#include "sim/sim.h"

namespace ob {

constexpr int kMaxShots = 16;

struct GfxShotStats {
  u32 frames = 0;
  double seconds = 0;
  double avgFps = 0;
  double lowFps = 0;  // 1 % low inside the shot
  double gpuMs = 0;
};

struct GfxResult {
  bool valid = false;
  bool complete = false;
  u32 frames = 0;
  double seconds = 0;
  double avgFps = 0, p1LowFps = 0, p01LowFps = 0, minFps = 0, maxFps = 0, medianFps = 0;
  double avgFrameMs = 0, p99FrameMs = 0, maxFrameMs = 0;
  double msSim = 0, msLists = 0, msRender = 0;  // CPU: simulation step, render list build, command recording (all per frame)
  double msGpu = 0;                             // GPU: shadow + main + post (per frame)
  bool gpuTimingValid = false;
  const char* boundBy = "";  // "GPU", "CPU" or "mixed" (UTF-8)
  double drawCalls = 0, trianglesM = 0, instances = 0, lights = 0, particles = 0;
  u64 checksum = 0;
  int shotCount = 0;
  GfxShotStats shots[kMaxShots];
  std::vector<float> fpsChart;  // about 120 points: average FPS of equal slices of the film
  int score = 0;
};

class GfxRun {
 public:
  // Prepares the run (allocates the simulation).  `warmupFrames` frames render the opening before the film is restarted.
  void start(const CityData* city, const ModelLibrary* lib, const Preset& preset, u32 warmupFrames = 40);
  void abort();

  // Steps the film by one frame and fills everything of `fd` except the UI vertices.
  void beginFrame(FrameData* fd);
  // Records the timing of the frame that was just submitted. Returns false after the last frame.
  bool endFrame(const RenderStats& st);
  // Call after Renderer::waitIdle() once endFrame() returned false.
  void finalize(double endTime);

  bool running() const { return state_ == State::Run; }
  bool warming() const { return state_ == State::Warmup; }
  bool finished() const { return state_ == State::Done; }
  bool aborted() const { return aborted_; }
  float progress() const;
  u32 frameIndex() const { return frame_; }
  u32 totalFrames() const { return (u32)(Director::kDuration * 30.f + 0.5f); }
  double elapsed() const;
  double fpsNow() const;                         // FPS of the last ~20 frames (HUD)
  double fpsAvgSoFar() const;
  const DirectorFrame& direction() const { return dir_.frame(); }
  const Sim& sim() const { return *sim_; }
  const GfxResult& result() const { return res_; }
  const std::vector<float>& frameMsHistory() const { return wallMs_; }

 private:
  enum class State { Idle, Warmup, Run, Done };
  struct Sample {
    float wallMs = 0, simMs = 0, listMs = 0, renderMs = 0, gpuMs = 0, drawCalls = 0, trisM = 0, inst = 0, lights = 0, parts = 0;
    u8 shot = 0;
  };
  void restartFilm();
  void commitPending(double now);

  const CityData* city_ = nullptr;
  const ModelLibrary* lib_ = nullptr;
  Preset preset_{};
  State state_ = State::Idle;
  bool aborted_ = false;
  std::unique_ptr<Sim> sim_;
  Director dir_;
  RenderLists lists_;
  u32 warmLeft_ = 0;
  u32 frame_ = 0;       // frames of the timed run started so far
  u32 warmDone_ = 0;
  double runStart_ = 0, lastStart_ = 0;
  bool havePending_ = false;
  Sample pending_;
  double tSimStart_ = 0, tSimEnd_ = 0, tListEnd_ = 0;
  std::vector<Sample> samples_;
  std::vector<float> wallMs_;
  GfxResult res_;
};

}  // namespace ob
