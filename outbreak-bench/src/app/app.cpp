#include "app/app.h"
#include "core/fsutil.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

#include "core/jobs.h"
#include "core/sysinfo.h"

namespace ob {

namespace fs = std::filesystem;

namespace {
constexpr u32 kCitySeed = 12345;

const char* modeKey(TestMode m) {
  switch (m) {
    case TestMode::Full: return "full";
    case TestMode::Graphics: return "gfx";
    case TestMode::Cpu: return "cpu";
    case TestMode::Stress: return "stress";
  }
  return "full";
}

bool parseMode(const std::string& s, TestMode* out) {
  for (int i = 0; i < kTestModeCount; i++)
    if (s == modeKey((TestMode)i)) {
      *out = (TestMode)i;
      return true;
    }
  return false;
}

void throttleTo(double fps, double* last) {
  const double target = 1.0 / fps;
  const double now = nowSeconds();
  if (*last > 0.0) {
    const double rest = target - (now - *last) - 0.0005;
    if (rest > 0.0) std::this_thread::sleep_for(std::chrono::duration<double>(rest));
  }
  *last = nowSeconds();
}
}  // namespace

App::App() {}
App::~App() { shutdown(); }

// ---------------------------------------------------------------------------------------------------------------------
// life cycle
bool App::init(const AppOptions& opt, std::string* error) {
  try {
    return initImpl(opt, error);
  } catch (const std::exception& e) {
    if (error) *error = e.what();
    broken_ = true;
    return false;
  }
}

bool App::initImpl(const AppOptions& opt, std::string* error) {
  opt_ = opt;
  if (opt_.dataDir.empty()) opt_.dataDir = ".";
  std::error_code ec;
  fs::create_directories(pathFromUtf8(opt_.dataDir), ec);
  jobs().start(opt_.threads);
  OB_LOG("%s %s - %d worker threads", kBenchName, kBenchVersion, jobs().threadCount());

  presetSel_ = (int)PresetId::Standard;
  modeSel_ = TestMode::Full;
  loadSettings();
  if (const Preset* p = presetByKey(opt_.preset.c_str())) presetSel_ = (int)p->id;
  TestMode m;
  if (!opt_.mode.empty() && parseMode(opt_.mode, &m)) modeSel_ = m;

  GfxConfig gc;
  gc.validation = opt_.validation;
  gc.wantSurface = !opt_.headless;
  gc.gpuIndex = opt_.gpu;
  if (!gfx_.init(gc, error)) return false;
  gfxReady_ = true;
  {  // persistent pipeline cache: shorter start-up from the second run on (it never influences the measured frames)
    std::ifstream f(pathFromUtf8(opt_.dataDir + "/pipeline_cache.bin"), std::ios::binary);
    if (f) {
      std::vector<char> blob((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
      if (!blob.empty()) gfx_.loadPipelineCache(blob.data(), blob.size());
    }
  }
  screen_ = Screen::Boot;
  bootStage_ = 0;
  bootStart_ = nowSeconds();
  return true;
}

void App::shutdown() {
  if (!gfxReady_) {
    jobs().stop();
    return;
  }
  cpuTest_.abort();
  gfxRun_.abort();
  menuSim_.reset();
  if (!broken_) {  // after an unrecoverable error the GPU state is unknown: leave it to the operating system
    try {
      if (rendererReady_) {
        renderer_.waitIdle();
        if (pipelineCacheDirty_) {
          std::vector<u8> blob = gfx_.pipelineCacheData();
          if (!blob.empty()) {
            std::ofstream f(pathFromUtf8(opt_.dataDir + "/pipeline_cache.bin"), std::ios::binary | std::ios::trunc);
            if (f) f.write((const char*)blob.data(), (std::streamsize)blob.size());
          }
        }
        renderer_.shutdown();
        rendererReady_ = false;
      }
      gfx_.shutdown();
    } catch (const std::exception& e) {
      OB_ERR("shutdown: %s", e.what());
    }
  }
  gfxReady_ = false;
  jobs().stop();
}

bool App::setWindow(const NativeWindow& w, u32 pixelW, u32 pixelH) {
  window_ = w;
  haveWindow_ = true;
  winW_ = pixelW;
  winH_ = pixelH;
  if (rendererReady_) {
    std::string err;
    if (!renderer_.attachWindow(window_, winW_, winH_, &err)) {
      fatalScreen("ウィンドウを作成できません: " + err);
      return false;
    }
  }
  return true;
}

void App::clearWindow() {
  if (testRunning()) abortTests("ウィンドウが失われたため、テストを中断しました");
  if (rendererReady_) renderer_.detachWindow();
  haveWindow_ = false;
}

void App::resize(u32 pixelW, u32 pixelH) {
  if (pixelW == winW_ && pixelH == winH_) return;
  winW_ = pixelW;
  winH_ = pixelH;
  if (rendererReady_ && renderer_.hasWindow() && pixelW > 0 && pixelH > 0) renderer_.resizeWindow(pixelW, pixelH);
}

void App::pointer(int id, PointerPhase phase, float x, float y) {
  if (id != 0) return;  // single pointer UI
  ptr_.x = x;
  ptr_.y = y;
  switch (phase) {
    case PointerPhase::Down:
      ptr_.down = true;
      ptr_.downEdge = true;
      ptr_.pressX = x;
      ptr_.pressY = y;
      break;
    case PointerPhase::Up:
      ptr_.down = false;
      ptr_.upEdge = true;
      break;
    case PointerPhase::Cancel: ptr_.down = false; break;
    case PointerPhase::Move: break;
  }
}

void App::key(Key k) {
  if (k == Key::Escape) {
    backEdge_ = true;
    return;
  }
  keyEdge_ = k;
}

bool App::back() {
  switch (screen_) {
    case Screen::Menu:
    case Screen::Fatal: return false;
    case Screen::Boot: return true;
    default: backEdge_ = true; return true;
  }
}

// ---------------------------------------------------------------------------------------------------------------------
// settings
void App::loadSettings() {
  std::ifstream f(pathFromUtf8(opt_.dataDir + "/settings.ini"));
  std::string line;
  while (std::getline(f, line)) {
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    std::string k = line.substr(0, eq), v = line.substr(eq + 1);
    while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
    if (k == "preset") {
      if (const Preset* p = presetByKey(v.c_str())) presetSel_ = (int)p->id;
    } else if (k == "mode") {
      TestMode m;
      if (parseMode(v, &m)) modeSel_ = m;
    } else if (k == "summary") {
      lastSummary_ = v;
    }
  }
}

void App::saveSettings() const {
  std::ofstream f(pathFromUtf8(opt_.dataDir + "/settings.ini"), std::ios::trunc);
  if (!f) return;
  f << "preset=" << preset(presetSel_).key << "\n";
  f << "mode=" << modeKey(modeSel_) << "\n";
  if (!lastSummary_.empty()) f << "summary=" << lastSummary_ << "\n";
}

std::string App::resultsDir() const { return opt_.dataDir + "/results"; }

// ---------------------------------------------------------------------------------------------------------------------
// renderer / assets
bool App::buildRenderer(int idx, std::string* error) {
  if (rendererReady_) {
    renderer_.waitIdle();
    renderer_.shutdown();
    rendererReady_ = false;
  }
  RenderConfig rc = preset(idx).render;
  rc.offscreenPresentW = opt_.offscreenW;
  rc.offscreenPresentH = opt_.offscreenH;
  if (!renderer_.init(&gfx_, rc, error)) return false;
  rendererReady_ = true;
  renderer_.setFontAtlas(tex_.font.data(), kFontAtlasW, kFontAtlasH);
  renderer_.setSignAtlas(tex_.signs.data(), kSignAtlasW, kSignAtlasH);
  renderer_.setNoiseTexture(tex_.noise.data(), tex_.noiseSize, tex_.noiseSize);
  renderer_.setParticleAtlas(tex_.particles.data(), tex_.particleSize, tex_.particleSize);
  if (assetsBuilt_) {
    renderer_.setStaticScene(city_.scene);
    renderer_.uploadSkinnedMeshes();
  }
  renderer_.finishResources();
  if (haveWindow_ && !renderer_.attachWindow(window_, winW_, winH_, error)) return false;
  loadedPreset_ = idx;
  pipelineCacheDirty_ = true;
  return true;
}

bool App::bootStep() {
  std::string err;
  switch (bootStage_) {
    case 0: buildTextures(&tex_); break;
    case 1:
      if (!buildRenderer(presetSel_, &err)) {
        fatalScreen("レンダラーを初期化できません: " + err);
        return false;
      }
      break;
    case 2: buildCity(&city_, kCitySeed); break;
    case 3: renderer_.setStaticScene(city_.scene); break;
    case 4:
      buildAllModels(renderer_, &lib_);
      renderer_.finishResources();
      assetsBuilt_ = true;
      break;
    case 5:
      initMenuScene();
      return true;
  }
  bootStage_++;
  return false;
}

void App::initMenuScene() {
  menuSim_.reset(new Sim());
  SimConfig sc;
  sc.zombieMax = 800;
  sc.particleMax = 16000;
  sc.corpseMax = 150;
  sc.fxScale = 0.6f;
  sc.streamPerSecond = 6.f;
  sc.heliAndEvents = true;
  menuSim_->init(&city_, &lib_, sc);
  menuDir_.reset();
  menuTime_ = 0;
}

void App::releaseMenuScene() {
  menuSim_.reset();
  menuLists_ = RenderLists();
}

void App::fatalScreen(const std::string& msg) {
  OB_ERR("%s", msg.c_str());
  fatalMsg_ = msg;
  screen_ = Screen::Fatal;
  exitCode_ = 1;
  if (!rendererReady_) broken_ = true;  // nothing to draw the message with
}

// ---------------------------------------------------------------------------------------------------------------------
// test flow
void App::startTests() {
  saveSettings();
  plan_.clear();
  stressTotal_ = 1;
  stressIter_ = 0;
  switch (modeSel_) {
    case TestMode::Full: plan_ = {TestMode::Graphics, TestMode::Cpu}; break;
    case TestMode::Graphics: plan_ = {TestMode::Graphics}; break;
    case TestMode::Cpu: plan_ = {TestMode::Cpu}; break;
    case TestMode::Stress:
      stressTotal_ = std::max(1, opt_.stressLoops);
      plan_ = {TestMode::Graphics, TestMode::Cpu};
      break;
  }
  planPos_ = 0;
  finished_.clear();
  current_ = BenchResult();
  releaseMenuScene();
  toast_.clear();
  cpuRing_.clear();
  startNextPart();
}

void App::startNextPart() {
  if (planPos_ >= plan_.size()) {
    finishAllTests(false);
    return;
  }
  prepKind_ = plan_[planPos_] == TestMode::Cpu ? PrepareKind::Cpu : PrepareKind::Gfx;
  screen_ = Screen::Prepare;
  prepareStep_ = 0;
  prepareStart_ = nowSeconds();
}

void App::framePrepare() {
  static double last = 0;
  throttleTo(60.0, &last);
  uiBegin();
  drawPrepare();
  submitUiOnly(1.f);
  if (prepareStep_ == 0) {  // the first frame only shows the "preparing" text; the blocking work follows
    prepareStep_ = 1;
    return;
  }
  if (loadedPreset_ != presetSel_) {
    const int wanted = presetSel_, previous = loadedPreset_;
    std::string err;
    bool ok = false;
    try {
      ok = buildRenderer(wanted, &err);
    } catch (const FatalError& e) {
      err = e.what();
    }
    if (!ok) {
      // typically not enough GPU memory for the bigger render targets: go back to the preset that worked
      OB_ERR("Preset %s could not be applied: %s", preset(wanted).key, err.c_str());
      renderer_.shutdown();
      rendererReady_ = false;
      loadedPreset_ = -1;
      const int fallback = (previous >= 0 && previous != wanted) ? previous : (int)PresetId::Lite;
      std::string err2;
      bool ok2 = false;
      if (fallback != wanted) {
        try {
          ok2 = buildRenderer(fallback, &err2);
        } catch (const FatalError& e) {
          err2 = e.what();
        }
      }
      if (!ok2) {
        rendererReady_ = false;
        throw FatalError("プリセットを適用できません: " + err);
      }
      presetSel_ = fallback;
      toast_ = std::string(preset(wanted).nameJa) + " を開始できません（GPUメモリ不足の可能性）。" + preset(fallback).nameJa + " に戻しました";
      toastTime_ = 9.f;
      gotoMenu();
      return;
    }
  }
  const Preset& p = preset(presetSel_);
  if (prepKind_ == PrepareKind::Gfx) {
    gfxRun_.start(&city_, &lib_, p, 40);
    shotNext_ = 0;
    runStartWall_ = nowSeconds();
    screen_ = Screen::RunGfx;
  } else {
    cpuTest_.start(&city_, &lib_, p);
    cpuShotTaken_ = false;
    screen_ = Screen::RunCpu;
  }
}

void App::fillEnv(BenchResult* r) const {
  const GpuInfo& g = gfx_.gpu();
  const Preset& p = preset(presetSel_);
  BenchEnv& e = r->env;
  e.timestamp = timestampUtc();
  e.presetKey = p.key;
  e.internalW = p.render.width;
  e.internalH = p.render.height;
  e.windowW = haveWindow_ ? winW_ : opt_.offscreenW;
  e.windowH = haveWindow_ ? winH_ : opt_.offscreenH;
  e.gpuName = g.name;
  e.gpuVendor = g.vendor;
  e.gpuDriver = g.driverString();
  e.gpuApi = g.apiString();
  e.gpuVendorId = g.vendorId;
  e.gpuDeviceId = g.deviceId;
  e.gpuLocalMB = g.deviceLocalBytes >> 20;
  e.unifiedMemory = g.unifiedMemory;
  e.presentMode = haveWindow_ ? "FIFO (non-blocking acquire, FPS not capped by the display)" : "offscreen";
  e.validation = opt_.validation;
  e.threads = jobs().threadCount();
#if defined(NDEBUG)
  e.buildInfo = std::string("release ") + OB_ARCH_NAME;
#else
  e.buildInfo = std::string("DEBUG ") + OB_ARCH_NAME;
  e.notes.push_back("デバッグビルドで計測されました。スコアは参考値です");
#endif
  if (opt_.validation) e.notes.push_back("Vulkanバリデーションレイヤー有効: スコアは参考値です");
  if (opt_.threads > 0) e.notes.push_back("スレッド数を手動指定して計測されました");
  if (opt_.maxFrames > 0) e.notes.push_back("フレーム数を制限した検証実行です: グラフィックススコアは無効です");
  if (g.type == VK_PHYSICAL_DEVICE_TYPE_CPU) e.notes.push_back("ソフトウェアレンダラー(CPU)で実行されました。GPUスコアは参考になりません");
  r->sys = sysInfo();
}

void App::writeResult(const BenchResult& r, const char* suffix) {
  std::error_code ec;
  fs::create_directories(pathFromUtf8(resultsDir()), ec);
  std::string name = resultsDir() + "/outbreak_" + r.env.presetKey + "_" + timestampForFile() + suffix + ".json";
  std::ofstream f(pathFromUtf8(name), std::ios::trunc | std::ios::binary);
  if (f) {
    const std::string json = toJson(r);
    f.write(json.data(), (std::streamsize)json.size());
    lastFile_ = name;
    OB_LOG("Result written: %s", name.c_str());
    if (opt_.headless) {  // command line runs (CI, automation): the summary goes to the log as well
      const std::string text = summaryText(r);
      std::fputs(text.c_str(), stdout);
      std::fflush(stdout);
    }
  } else {
    OB_WARN("Could not write %s", name.c_str());
    lastFile_.clear();
  }
}

void App::finishPart() {
  const TestMode part = plan_[planPos_];
  if (part == TestMode::Graphics) {
    current_.hasGfx = true;
    current_.gfx = gfxRun_.result();
    if (opt_.maxFrames > 0) {
      current_.gfx.valid = false;
      current_.gfx.score = 0;
    }
  } else {
    current_.hasCpu = true;
    current_.cpu = cpuTest_.result();
  }
  planPos_++;
  if (planPos_ < plan_.size()) {
    startNextPart();
    return;
  }
  // one complete run
  fillEnv(&current_);
  current_.finalizeScores();
  char suffix[16] = "";
  if (stressTotal_ > 1) std::snprintf(suffix, sizeof suffix, "_run%02d", stressIter_ + 1);
  writeResult(current_, suffix);
  finished_.push_back(current_);
  stressIter_++;
  if (stressIter_ < stressTotal_) {
    current_ = BenchResult();
    planPos_ = 0;
    startNextPart();
    return;
  }
  finishAllTests(false);
}

void App::finishAllTests(bool aborted) {
  (void)aborted;
  if (!finished_.empty()) {
    const BenchResult& r = finished_.back();
    char b[160];
    if (r.overall > 0) std::snprintf(b, sizeof b, "%s / 総合 %d (GFX %d / CPU %d)", r.env.presetKey.c_str(), r.overall, r.gfx.score, r.cpu.scoreMulti);
    else if (r.hasGfx && r.gfx.valid) std::snprintf(b, sizeof b, "%s / グラフィックス %d", r.env.presetKey.c_str(), r.gfx.score);
    else if (r.hasCpu && r.cpu.valid) std::snprintf(b, sizeof b, "%s / CPU %d", r.env.presetKey.c_str(), r.cpu.scoreMulti);
    else b[0] = 0;
    lastSummary_ = b;
    saveSettings();
  }
  screen_ = Screen::Results;
  resultShotTaken_ = false;
  resultTab_ = 0;
  resultScroll_ = 0;
}

void App::abortTests(const char* why) {
  gfxRun_.abort();
  cpuTest_.abort();
  toast_ = why;
  toastTime_ = 5.f;
  gotoMenu();
}

void App::gotoMenu() {
  screen_ = Screen::Menu;
  lastMenuFrame_ = 0;
  if (!menuSim_ && assetsBuilt_) initMenuScene();
}

// ---------------------------------------------------------------------------------------------------------------------
// frames
void App::submit(FrameData& fd) {
  fd.ui = ui_.data();
  fd.uiVertexCount = ui_.count();
  renderer_.renderFrame(fd);
}

void App::submitUiOnly(float, float) {
  FrameData fd;
  fd.uiOnly = true;
  fd.frame = frameCounter_;
  submit(fd);
}

void App::takeShot(const std::string& name) {
  if (opt_.screenshotDir.empty()) return;
  std::error_code ec;
  fs::create_directories(pathFromUtf8(opt_.screenshotDir), ec);
  renderer_.requestScreenshot(opt_.screenshotDir + "/" + name + ".png", !haveWindow_);
}

bool App::frame() {
  if (broken_) return false;
  try {
    return frameImpl();
  } catch (const std::exception& e) {
    return failFatal(e.what());
  }
}

bool App::failFatal(const std::string& msg) {
  OB_ERR("Unrecoverable error: %s", msg.c_str());
  fatalMsg_ = msg;
  exitCode_ = 1;
  broken_ = true;
  return false;
}

bool App::frameImpl() {
  if (quit_) return false;
  frameCounter_++;
  if (screen_ != Screen::Fatal && !opt_.headless && (!haveWindow_ || winW_ == 0 || winH_ == 0)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
    ptr_.downEdge = ptr_.upEdge = false;
    keyEdge_ = Key::None;
    backEdge_ = false;
    return true;
  }
  switch (screen_) {
    case Screen::Boot: frameBoot(); break;
    case Screen::Menu: frameMenu(); break;
    case Screen::Prepare: framePrepare(); break;
    case Screen::RunGfx: frameGfx(); break;
    case Screen::RunCpu: frameCpu(); break;
    case Screen::Results: frameResults(); break;
    case Screen::Fatal: frameFatal(); break;
  }
  if (toastTime_ > 0.f) toastTime_ -= 1.f / 30.f;
  ptr_.downEdge = ptr_.upEdge = false;
  keyEdge_ = Key::None;
  backEdge_ = false;
  return !quit_;
}

void App::frameBoot() {
  static double last = 0;
  if (bootStage_ >= 2) {  // from here on the font atlas is on the GPU: show what is being prepared
    throttleTo(60.0, &last);
    uiBegin();
    drawBoot();
    submitUiOnly(1.f);
  }
  const bool done = bootStep();
  if (screen_ == Screen::Fatal) return;
  if (done) {
    if (pipelineCacheDirty_) {
      std::vector<u8> blob = gfx_.pipelineCacheData();
      if (!blob.empty()) {
        std::ofstream f(pathFromUtf8(opt_.dataDir + "/pipeline_cache.bin"), std::ios::binary | std::ios::trunc);
        if (f) f.write((const char*)blob.data(), (std::streamsize)blob.size());
        pipelineCacheDirty_ = false;
      }
    }
    OB_LOG("Boot finished in %.2f s", nowSeconds() - bootStart_);
    screen_ = Screen::Menu;
    lastMenuFrame_ = 0;
    if (opt_.autoRun) startTests();
  }
}

void App::frameMenu() {
  throttleTo(30.0, &lastMenuFrame_);
  menuTime_ += 1.0 / 30.0;
  FrameData fd;
  if (menuSim_) {
    menuSim_->step(1.f / 30.f);
    menuDir_.composeMenu(*menuSim_, (float)menuTime_);
    const DirectorFrame& d = menuDir_.frame();
    const RenderConfig& rc = renderer_.config();
    RenderParams rp;
    rp.cam = d.cam;
    rp.aspect = (float)rc.width / (float)rc.height;
    rp.night = d.night;
    rp.wet = d.wet;
    rp.maxInstances = rc.maxInstances;
    rp.maxBones = rc.maxBones;
    rp.maxParticles = rc.maxParticles;
    rp.maxLines = rc.maxLines;
    rp.maxCones = rc.maxCones;
    menuSim_->buildRenderLists(rp, &menuLists_);
    fd.cam = d.cam;
    fd.env = d.env;
    fd.post = d.post;
    fd.time = (float)menuSim_->time();
    fd.instances = menuLists_.inst.data();
    fd.instanceCount = (u32)menuLists_.inst.size();
    fd.bones = menuLists_.bones.data();
    fd.boneCount = (u32)menuLists_.bones.size();
    fd.partAlpha = menuLists_.alpha.data();
    fd.partAlphaCount = (u32)menuLists_.alpha.size();
    fd.partAdd = menuLists_.add.data();
    fd.partAddCount = (u32)menuLists_.add.size();
    fd.lines = menuLists_.lines.data();
    fd.lineCount = (u32)menuLists_.lines.size();
    fd.cones = menuLists_.cones.data();
    fd.coneCount = (u32)menuLists_.cones.size();
    fd.lights = menuLists_.lights.data();
    fd.lightCount = (u32)menuLists_.lights.size();
    fd.post.fade = 0.f;
  } else {
    fd.uiOnly = true;
  }
  fd.frame = frameCounter_;
  uiBegin();
  drawMenu();
  if (!opt_.screenshotDir.empty() && frameCounter_ == 40) takeShot("menu");
  submit(fd);
  if (opt_.exitWhenDone && !opt_.autoRun && frameCounter_ > 44) quit_ = true;  // testing: menu screenshot, then leave
  if (wantStart_) {  // after submit: the start releases the menu scene the frame data points into
    wantStart_ = false;
    startTests();
  }
}

void App::frameGfx() {
  if (backEdge_) {
    abortTests("テストを中断しました");
    return;
  }
  FrameData fd;
  gfxRun_.beginFrame(&fd);
  fd.uiOnly = false;
  // screenshots at requested film times (testing)
  if (!opt_.screenshotDir.empty() && gfxRun_.running() && shotNext_ < opt_.shotTimes.size()) {
    if (gfxRun_.direction().shot >= 0 && gfxRun_.frameIndex() >= (u32)(opt_.shotTimes[shotNext_] * 30.f)) {
      char nm[64];
      std::snprintf(nm, sizeof nm, "film_T%05.1f", opt_.shotTimes[shotNext_]);
      takeShot(nm);
      shotNext_++;
    }
  }
  uiBegin();
  drawGfxHud();
  submit(fd);
  bool more = gfxRun_.endFrame(renderer_.stats());
  if (opt_.maxFrames > 0 && gfxRun_.running() && gfxRun_.frameIndex() >= opt_.maxFrames) more = false;
  if (!more) {
    renderer_.waitIdle();
    gfxRun_.finalize(nowSeconds());
    finishPart();
  }
}

void App::frameCpu() {
  if (backEdge_) {
    abortTests("テストを中断しました");
    return;
  }
  const bool done = cpuTest_.run(0.045);
  uiBegin();
  drawCpu();
  if (!opt_.screenshotDir.empty() && !cpuShotTaken_ && cpuTest_.progress() > 0.35f) {
    takeShot("cpu_test");
    cpuShotTaken_ = true;
  }
  submitUiOnly(1.f);
  if (done) finishPart();
}

void App::frameResults() {
  static double last = 0;
  throttleTo(30.0, &last);
  uiBegin();
  drawResults();
  if (!opt_.screenshotDir.empty() && !resultShotTaken_ && frameCounter_ > 0) {
    takeShot("results");
    resultShotTaken_ = true;
  } else if (opt_.autoRun && opt_.exitWhenDone && (opt_.screenshotDir.empty() || resultShotTaken_)) {
    static int wait = 0;
    if (++wait > 3) quit_ = true;
  }
  submitUiOnly(1.f);
  if (backEdge_) gotoMenu();
}

void App::frameFatal() {
  static double last = 0;
  throttleTo(30.0, &last);
  if (!rendererReady_) {
    quit_ = true;
    return;
  }
  uiBegin();
  drawFatal();
  submitUiOnly(1.f);
  if (backEdge_ || opt_.exitWhenDone) quit_ = true;
}

}  // namespace ob
