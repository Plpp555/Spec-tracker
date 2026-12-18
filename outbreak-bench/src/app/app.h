// Outbreak Bench - application: boot, menu, test runs, results.  Platform independent; the platform layers (Win32, Android,
// Linux) only create the window, pump events and call App::frame().
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "assets/city.h"
#include "assets/textures.h"
#include "bench/cpu_test.h"
#include "bench/gfx_test.h"
#include "bench/presets.h"
#include "bench/report.h"
#include "camera/director.h"
#include "gfx/renderer.h"
#include "gfx/ui_batch.h"
#include "sim/sim.h"

namespace ob {

enum class TestMode { Full = 0, Graphics = 1, Cpu = 2, Stress = 3 };
constexpr int kTestModeCount = 4;

struct AppOptions {
  std::string dataDir;                // settings, results, pipeline cache
  bool headless = false;              // no window: render offscreen
  bool autoRun = false;               // start the selected test right after boot
  bool exitWhenDone = false;          // quit once the auto run has finished
  std::string preset;                 // "lite" | "standard" | "extreme"; empty = last used
  std::string mode;                   // "full" | "gfx" | "cpu" | "stress"; empty = last used
  int threads = 0;                    // 0 = every logical core
  int gpu = -1;                       // -1 = automatic
  bool validation = false;            // Vulkan validation layers
  u32 maxFrames = 0;                  // testing: stop the graphics run after this many frames (the result is marked incomplete)
  int stressLoops = 10;
  std::string screenshotDir;          // testing: write PNGs of the menu, the film at `shotTimes`, the CPU screen and the result
  std::vector<float> shotTimes;       // film seconds
  u32 offscreenW = 1280, offscreenH = 720;
  bool keepMenuBackdrop = true;
  bool fullscreen = false;            // Windows: start in borderless fullscreen
};

enum class PointerPhase { Down, Move, Up, Cancel };
enum class Key { None, Enter, Space, Escape, Left, Right, Up, Down, Tab };

class App {
 public:
  App();
  ~App();

  bool init(const AppOptions& opt, std::string* error);
  void shutdown();

  // window life cycle (windowed mode)
  bool setWindow(const NativeWindow& w, u32 pixelW, u32 pixelH);
  void clearWindow();
  void resize(u32 pixelW, u32 pixelH);

  // input (window pixels)
  void pointer(int id, PointerPhase phase, float x, float y);
  void key(Key k);
  // Android back button / system back gesture. Returns true when the app handled it.
  bool back();

  // One iteration of the main loop. Returns false when the application wants to quit.
  bool frame();
  int exitCode() const { return exitCode_; }
  const std::string& fatalMessage() const { return fatalMsg_; }
  void setTouchMode(bool touch) { touchInput_ = touch; }
  // Platform hook for the result screen: copy to the clipboard (Windows) or open the share sheet (Android).  `label` is the text of
  // the button (UTF-8).  Without a handler the button is not shown.
  void setExportHandler(std::function<void(const std::string&)> fn, const char* label) {
    exportFn_ = std::move(fn);
    exportLabel_ = label ? label : "";
  }
  // True when the application stopped because of an unrecoverable error that could not be shown inside the window: the
  // platform layer has to display fatalMessage() itself (message box / dialog).
  bool needsExternalMessage() const { return broken_; }
  bool testRunning() const { return screen_ == Screen::RunGfx || screen_ == Screen::RunCpu || screen_ == Screen::Prepare; }

 private:
  enum class Screen { Boot, Menu, Prepare, RunGfx, RunCpu, Results, Fatal };
  enum class PrepareKind { Gfx, Cpu };

  // ---- lifecycle / boot ----
  bool initImpl(const AppOptions& opt, std::string* error);
  bool frameImpl();
  bool failFatal(const std::string& msg);
  bool bootStep();
  bool buildRenderer(int presetIndex, std::string* error);
  void loadSettings();
  void saveSettings() const;
  void initMenuScene();
  void releaseMenuScene();
  std::string resultsDir() const;

  // ---- flow ----
  void startTests();
  void startNextPart();
  void beginGfx();
  void beginCpu();
  void finishPart();
  void finishAllTests(bool aborted);
  void abortTests(const char* why);
  void gotoMenu();
  void writeResult(const BenchResult& r, const char* suffix);
  void fillEnv(BenchResult* r) const;
  void fatalScreen(const std::string& msg);

  // ---- per screen frames ----
  void frameBoot();
  void frameMenu();
  void framePrepare();
  void frameGfx();
  void frameCpu();
  void frameResults();
  void frameFatal();
  void submitUiOnly(float fade, float darken = 0.f);
  void submit(FrameData& fd);
  void takeShot(const std::string& name);

  // ---- UI (app_ui.cpp) ----
  struct UiState;
  void uiBegin();
  void drawBoot();
  void drawMenu();
  void drawPrepare();
  void drawGfxHud();
  void drawCpu();
  void drawResults();
  void drawFatal();
  void drawBackdropDim(float a);
  void pictureRect(float* x, float* y, float* w, float* h) const;

  // ---- state ----
  AppOptions opt_;
  Screen screen_ = Screen::Boot;
  int exitCode_ = 0;
  bool quit_ = false;
  bool broken_ = false;  // unrecoverable error: no more GPU work, the platform layer shows fatalMsg_
  std::string fatalMsg_;

  GfxDevice gfx_;
  Renderer renderer_;
  bool gfxReady_ = false, rendererReady_ = false, assetsBuilt_ = false;
  int loadedPreset_ = -1;
  CityData city_;
  TextureSet tex_;
  ModelLibrary lib_;
  bool pipelineCacheDirty_ = true;

  NativeWindow window_;
  bool haveWindow_ = false;
  u32 winW_ = 0, winH_ = 0;

  // boot
  int bootStage_ = 0;
  double bootStart_ = 0;
  std::string bootText_;

  // menu
  int presetSel_ = 1;
  TestMode modeSel_ = TestMode::Full;
  std::unique_ptr<Sim> menuSim_;
  Director menuDir_;
  RenderLists menuLists_;
  double menuTime_ = 0;
  double lastMenuFrame_ = 0;
  u32 frameCounter_ = 0;
  bool touchInput_ = false;
  std::function<void(const std::string&)> exportFn_;
  std::string exportLabel_;
  bool wantStart_ = false;
  std::vector<float> cpuRing_;
  std::string lastSummary_;

  // run
  PrepareKind prepKind_ = PrepareKind::Gfx;
  std::vector<TestMode> plan_;  // parts still to run: Graphics / Cpu
  size_t planPos_ = 0;
  int stressIter_ = 0;
  int stressTotal_ = 1;
  BenchResult current_;
  std::vector<BenchResult> finished_;
  std::string lastFile_;
  GfxRun gfxRun_;
  CpuTest cpuTest_;
  double prepareStart_ = 0;
  int prepareStep_ = 0;
  size_t shotNext_ = 0;
  bool resultShotTaken_ = false;
  bool cpuShotTaken_ = false;
  float toastTime_ = 0;
  std::string toast_;
  double runStartWall_ = 0;
  bool wasAborted_ = false;

  // input
  struct Pointer {
    float x = 0, y = 0, pressX = 0, pressY = 0;
    bool down = false, downEdge = false, upEdge = false;
  } ptr_;
  Key keyEdge_ = Key::None;
  bool backEdge_ = false;

  // ui
  UiBatch ui_;
  float uiScale_ = 1.f, uiW_ = 1280.f, uiH_ = 720.f, uiOx_ = 0.f, uiOy_ = 0.f;
  float resultScroll_ = 0.f;
  int resultTab_ = 0;
};

}  // namespace ob
