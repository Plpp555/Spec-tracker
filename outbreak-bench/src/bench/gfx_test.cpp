#include "bench/gfx_test.h"

#include "bench/score.h"

namespace ob {

namespace {
constexpr float kFilmDt = 1.f / 30.f;

double percentile(std::vector<float>& sorted, double q) {
  if (sorted.empty()) return 0.0;
  size_t i = (size_t)std::ceil(q * (double)sorted.size());
  if (i < 1) i = 1;
  if (i > sorted.size()) i = sorted.size();
  return (double)sorted[i - 1];
}
}  // namespace

void GfxRun::start(const CityData* city, const ModelLibrary* lib, const Preset& preset, u32 warmupFrames) {
  city_ = city;
  lib_ = lib;
  preset_ = preset;
  aborted_ = false;
  res_ = GfxResult();
  samples_.clear();
  samples_.reserve(3600);
  wallMs_.clear();
  wallMs_.reserve(3600);
  havePending_ = false;
  frame_ = 0;
  warmDone_ = 0;
  warmLeft_ = warmupFrames;
  restartFilm();
  state_ = warmupFrames > 0 ? State::Warmup : State::Run;
}

void GfxRun::restartFilm() {
  sim_.reset(new Sim());
  sim_->init(city_, lib_, preset_.sim);
  dir_.reset();
  frame_ = 0;
  samples_.clear();
  wallMs_.clear();
  havePending_ = false;
  state_ = State::Run;
}

void GfxRun::abort() {
  if (state_ == State::Done) return;
  aborted_ = true;
  state_ = State::Done;
}

void GfxRun::commitPending(double now) {
  if (!havePending_) return;
  pending_.wallMs = (float)((now - lastStart_) * 1000.0);
  samples_.push_back(pending_);
  wallMs_.push_back(pending_.wallMs);
  havePending_ = false;
}

void GfxRun::beginFrame(FrameData* fd) {
  const bool warm = state_ == State::Warmup;
  const double now = nowSeconds();
  if (state_ == State::Run) {
    if (frame_ == 0) runStart_ = now;
    commitPending(now);
    lastStart_ = now;
  }
  const double ts0 = nowSeconds();
  const float scale = dir_.preStep(*sim_, kFilmDt);
  sim_->step(kFilmDt * scale);
  dir_.compose(*sim_);
  const double ts1 = nowSeconds();
  const DirectorFrame& d = dir_.frame();

  RenderParams rp;
  rp.cam = d.cam;
  rp.aspect = (float)preset_.render.width / (float)preset_.render.height;
  rp.night = warm ? 1.f : d.night;  // the warm-up touches the night-only passes (search light cones, lamps)
  rp.wet = d.wet;
  rp.maxInstances = preset_.render.maxInstances;
  rp.maxBones = preset_.render.maxBones;
  rp.maxParticles = preset_.render.maxParticles;
  rp.maxLines = preset_.render.maxLines;
  rp.maxCones = preset_.render.maxCones;
  sim_->buildRenderLists(rp, &lists_);
  const double ts2 = nowSeconds();

  *fd = FrameData();
  fd->cam = d.cam;
  fd->env = d.env;
  fd->post = d.post;
  if (warm) {
    fd->env.rain = 0.6f;  // warm up the rain pass as well; the picture is covered by the "preparing" screen
    fd->post.fade = std::max(fd->post.fade, 0.7f);
  }
  fd->time = (float)sim_->time();
  fd->dt = kFilmDt;
  fd->frame = warm ? warmDone_ : frame_;
  fd->cut = d.cut || (!warm && frame_ == 0) || (warm && warmDone_ == 0);
  fd->instances = lists_.inst.data();
  fd->instanceCount = (u32)lists_.inst.size();
  fd->bones = lists_.bones.data();
  fd->boneCount = (u32)lists_.bones.size();
  fd->partAlpha = lists_.alpha.data();
  fd->partAlphaCount = (u32)lists_.alpha.size();
  fd->partAdd = lists_.add.data();
  fd->partAddCount = (u32)lists_.add.size();
  fd->lines = lists_.lines.data();
  fd->lineCount = (u32)lists_.lines.size();
  fd->cones = lists_.cones.data();
  fd->coneCount = (u32)lists_.cones.size();
  fd->lights = lists_.lights.data();
  fd->lightCount = (u32)lists_.lights.size();

  pending_ = Sample();
  pending_.simMs = (float)((ts1 - ts0) * 1000.0);
  pending_.listMs = (float)((ts2 - ts1) * 1000.0);
  pending_.shot = (u8)std::min(d.shot, kMaxShots - 1);
  havePending_ = !warm;
  tSimStart_ = ts0;
  tSimEnd_ = ts1;
  tListEnd_ = ts2;
}

bool GfxRun::endFrame(const RenderStats& st) {
  if (state_ == State::Warmup) {
    warmDone_++;
    if (warmLeft_ > 0) warmLeft_--;
    if (warmLeft_ == 0) restartFilm();
    return true;
  }
  if (state_ != State::Run) return false;
  pending_.renderMs = (float)(st.cpuCullMs + st.cpuBinMs + st.cpuUploadMs + st.cpuRecordMs + st.cpuSortMs);
  pending_.gpuMs = st.gpuValid ? (float)(st.gpuTotalMs + st.gpuPresentMs) : 0.f;
  pending_.drawCalls = (float)st.drawCalls;
  pending_.trisM = (float)((double)(st.trianglesMain + st.trianglesShadow) * 1e-6);
  pending_.inst = (float)st.instancesVisible;
  pending_.lights = (float)st.lightsActive;
  pending_.parts = (float)st.particles;
  if (st.gpuValid) res_.gpuTimingValid = true;
  frame_++;
  if (dir_.finished()) return false;
  return true;
}

void GfxRun::finalize(double endTime) {
  if (state_ == State::Done && samples_.empty() && !havePending_) return;
  if (havePending_) {
    pending_.wallMs = (float)((endTime - lastStart_) * 1000.0);
    samples_.push_back(pending_);
    wallMs_.push_back(pending_.wallMs);
    havePending_ = false;
  }
  state_ = State::Done;
  GfxResult& r = res_;
  const bool gpuValid = r.gpuTimingValid;
  r = GfxResult();
  r.gpuTimingValid = gpuValid;
  const size_t n = samples_.size();
  if (n == 0) return;
  r.frames = (u32)n;
  r.seconds = std::max(1e-6, endTime - runStart_);
  r.avgFps = (double)n / r.seconds;
  r.avgFrameMs = r.seconds * 1000.0 / (double)n;

  std::vector<float> sorted(wallMs_);
  std::sort(sorted.begin(), sorted.end());
  r.p99FrameMs = percentile(sorted, 0.99);
  const double p999 = percentile(sorted, 0.999);
  r.maxFrameMs = (double)sorted.back();
  r.p1LowFps = 1000.0 / std::max(0.01, r.p99FrameMs);
  r.p01LowFps = 1000.0 / std::max(0.01, p999);
  r.minFps = 1000.0 / std::max(0.01, r.maxFrameMs);
  r.maxFps = 1000.0 / std::max(0.01, (double)sorted.front());
  r.medianFps = 1000.0 / std::max(0.01, percentile(sorted, 0.5));

  double sSim = 0, sList = 0, sRender = 0, sGpu = 0, sDraw = 0, sTris = 0, sInst = 0, sLights = 0, sParts = 0;
  for (const Sample& s : samples_) {
    sSim += s.simMs;
    sList += s.listMs;
    sRender += s.renderMs;
    sGpu += s.gpuMs;
    sDraw += s.drawCalls;
    sTris += s.trisM;
    sInst += s.inst;
    sLights += s.lights;
    sParts += s.parts;
  }
  const double inv = 1.0 / (double)n;
  r.msSim = sSim * inv;
  r.msLists = sList * inv;
  r.msRender = sRender * inv;
  r.msGpu = sGpu * inv;
  r.drawCalls = sDraw * inv;
  r.trianglesM = sTris * inv;
  r.instances = sInst * inv;
  r.lights = sLights * inv;
  r.particles = sParts * inv;
  const double cpuMs = r.msSim + r.msLists + r.msRender;
  if (r.gpuTimingValid && r.msGpu > 0.8 * r.avgFrameMs) r.boundBy = "GPU";
  else if (cpuMs > 0.8 * r.avgFrameMs) r.boundBy = "CPU";
  else r.boundBy = "mixed";

  // FPS chart
  const size_t points = std::min<size_t>(120, n);
  for (size_t p = 0; p < points; p++) {
    const size_t a = p * n / points, b = (p + 1) * n / points;
    double sum = 0;
    for (size_t i = a; i < b; i++) sum += (double)samples_[i].wallMs;
    r.fpsChart.push_back(sum > 0 ? (float)(1000.0 * (double)(b - a) / sum) : 0.f);
  }

  // per shot
  r.shotCount = std::min(Director::shotCount(), kMaxShots);
  for (int si = 0; si < r.shotCount; si++) {
    std::vector<float> ms;
    double sum = 0, gpu = 0;
    for (const Sample& s : samples_)
      if (s.shot == si) {
        ms.push_back(s.wallMs);
        sum += (double)s.wallMs;
        gpu += (double)s.gpuMs;
      }
    GfxShotStats& g = r.shots[si];
    g.frames = (u32)ms.size();
    if (ms.empty()) continue;
    g.seconds = sum * 1e-3;
    g.avgFps = 1000.0 * (double)ms.size() / std::max(1e-6, sum);
    std::sort(ms.begin(), ms.end());
    g.lowFps = 1000.0 / std::max(0.01, percentile(ms, 0.99));
    g.gpuMs = gpu / (double)ms.size();
  }
  r.checksum = sim_ ? sim_->checksum() : 0;
  r.complete = !aborted_ && dir_.finished();
  r.valid = r.complete && n >= 100;
  r.score = r.valid ? gfxScore(r.avgFps, r.p1LowFps) : 0;
}

float GfxRun::progress() const {
  if (state_ == State::Warmup) {
    const float tot = (float)(warmDone_ + warmLeft_);
    return tot > 0 ? (float)warmDone_ / tot : 0.f;
  }
  if (state_ == State::Done) return 1.f;
  return std::min(1.f, (float)frame_ / (float)totalFrames());
}

double GfxRun::elapsed() const { return state_ == State::Run ? nowSeconds() - runStart_ : (state_ == State::Done ? res_.seconds : 0.0); }

double GfxRun::fpsNow() const {
  const size_t n = wallMs_.size();
  if (n == 0) return 0.0;
  const size_t k = std::min<size_t>(n, 20);
  double sum = 0;
  for (size_t i = n - k; i < n; i++) sum += (double)wallMs_[i];
  return sum > 0 ? 1000.0 * (double)k / sum : 0.0;
}

double GfxRun::fpsAvgSoFar() const {
  if (state_ != State::Run || frame_ == 0) return 0.0;
  const double e = nowSeconds() - runStart_;
  return e > 0 ? (double)frame_ / e : 0.0;
}

}  // namespace ob
