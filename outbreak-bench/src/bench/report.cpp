#include "bench/report.h"

#include <ctime>

#include "camera/director.h"

namespace ob {

namespace {

class Json {
 public:
  void beginObject(const char* key = nullptr) { open(key, '{', false); }
  void endObject() { close('}'); }
  void beginArray(const char* key = nullptr, bool inlineItems = false) { open(key, '[', inlineItems); }
  void endArray() { close(']'); }
  void kv(const char* key, double v, int decimals = 3) {
    head(key);
    char b[64];
    if (!std::isfinite(v)) v = 0.0;
    std::snprintf(b, sizeof b, "%.*f", decimals, v);
    out_ += b;
  }
  void kv(const char* key, int v) {
    head(key);
    out_ += std::to_string(v);
  }
  void kv(const char* key, u32 v) {
    head(key);
    out_ += std::to_string(v);
  }
  void kv(const char* key, u64 v) {
    head(key);
    out_ += std::to_string(v);
  }
  void kv(const char* key, bool v) {
    head(key);
    out_ += v ? "true" : "false";
  }
  void kv(const char* key, const std::string& v) {
    head(key);
    quote(v);
  }
  void kv(const char* key, const char* v) { kv(key, std::string(v ? v : "")); }
  // numbers inside an array
  void num(double v, int decimals = 2) {
    head(nullptr);
    char b[64];
    if (!std::isfinite(v)) v = 0.0;
    std::snprintf(b, sizeof b, "%.*f", decimals, v);
    out_ += b;
  }
  void str(const std::string& v) {
    head(nullptr);
    quote(v);
  }
  const std::string& text() const { return out_; }

 private:
  void indent() {
    out_ += '\n';
    out_.append(stack_.size() * 2, ' ');
  }
  void head(const char* key) {
    if (!stack_.empty()) {
      if (!first_.back()) out_ += ',';
      first_.back() = false;
      if (stack_.back() == '{') {
        indent();
      } else if (inlineArray_.back()) {
        out_ += ' ';
      } else {
        indent();
      }
    }
    if (key) {
      quote(key);
      out_ += ": ";
    }
  }
  void open(const char* key, char c, bool inlineItems) {
    head(key);
    out_ += c;
    stack_.push_back(c);
    first_.push_back(true);
    inlineArray_.push_back(inlineItems);
  }
  void close(char c) {
    const bool wasEmpty = first_.back();
    const bool inl = inlineArray_.back();
    stack_.pop_back();
    first_.pop_back();
    inlineArray_.pop_back();
    if (!wasEmpty && !inl) indent();
    out_ += c;
  }
  void quote(const std::string& s) {
    out_ += '"';
    for (unsigned char ch : s) {
      switch (ch) {
        case '"': out_ += "\\\""; break;
        case '\\': out_ += "\\\\"; break;
        case '\n': out_ += "\\n"; break;
        case '\r': out_ += "\\r"; break;
        case '\t': out_ += "\\t"; break;
        default:
          if (ch < 0x20) {
            char b[8];
            std::snprintf(b, sizeof b, "\\u%04x", ch);
            out_ += b;
          } else {
            out_ += (char)ch;
          }
      }
    }
    out_ += '"';
  }
  std::string out_;
  std::vector<char> stack_;
  std::vector<bool> first_;
  std::vector<bool> inlineArray_;
};

std::string hex64(u64 v) {
  char b[24];
  std::snprintf(b, sizeof b, "%016llx", (unsigned long long)v);
  return b;
}

std::string stampWith(const char* fmt) {
  std::time_t t = std::time(nullptr);
  std::tm tmv{};
#if defined(_WIN32)
  gmtime_s(&tmv, &t);
#else
  gmtime_r(&t, &tmv);
#endif
  char b[64];
  std::strftime(b, sizeof b, fmt, &tmv);
  return b;
}

}  // namespace

std::string timestampUtc() { return stampWith("%Y-%m-%dT%H:%M:%SZ"); }
std::string timestampForFile() { return stampWith("%Y%m%d_%H%M%S"); }

void BenchResult::finalizeScores() {
  overall = 0;
  if (hasGfx && hasCpu && gfx.valid && cpu.valid) overall = overallScore(gfx.score, cpu.scoreMulti);
}

std::string toJson(const BenchResult& r) {
  Json j;
  j.beginObject();
  j.kv("benchmark", kBenchName);
  j.kv("version", r.env.benchVersion);
  j.kv("timestampUtc", r.env.timestamp);
  j.kv("preset", r.env.presetKey);
  j.beginObject("scores");
  j.kv("overall", r.overall);
  j.kv("graphics", r.hasGfx && r.gfx.valid ? r.gfx.score : 0);
  j.kv("cpuMultiCore", r.hasCpu && r.cpu.valid ? r.cpu.scoreMulti : 0);
  j.kv("cpuSingleCore", r.hasCpu && r.cpu.valid ? r.cpu.scoreSingle : 0);
  j.endObject();

  j.beginObject("system");
  j.kv("os", r.sys.osName);
  j.kv("deviceVendor", r.sys.deviceVendor);
  j.kv("deviceModel", r.sys.deviceModel);
  j.kv("socVendor", r.sys.socVendor);
  j.kv("socModel", r.sys.socModel);
  j.kv("cpuVendor", r.sys.cpuVendor);
  j.kv("cpuBrand", r.sys.cpuBrand);
  j.kv("cpuArch", r.sys.cpuArch);
  j.kv("logicalCores", r.sys.logicalCores);
  j.kv("physicalCores", r.sys.physicalCores);
  j.kv("clusters", r.sys.clusterSummary);
  j.kv("memoryMB", (u64)(r.sys.memTotalBytes >> 20));
  j.kv("compiler", r.sys.compiler);
  j.kv("build", r.env.buildInfo);
  j.endObject();

  j.beginObject("gpu");
  j.kv("name", r.env.gpuName);
  j.kv("vendor", r.env.gpuVendor);
  j.kv("vendorId", r.env.gpuVendorId);
  j.kv("deviceId", r.env.gpuDeviceId);
  j.kv("driver", r.env.gpuDriver);
  j.kv("api", r.env.gpuApi);
  j.kv("deviceLocalMB", r.env.gpuLocalMB);
  j.kv("unifiedMemory", r.env.unifiedMemory);
  j.kv("presentMode", r.env.presentMode);
  j.kv("validationLayers", r.env.validation);
  j.endObject();

  j.beginObject("setup");
  j.kv("internalWidth", r.env.internalW);
  j.kv("internalHeight", r.env.internalH);
  j.kv("windowWidth", r.env.windowW);
  j.kv("windowHeight", r.env.windowH);
  j.kv("threads", r.env.threads);
  j.endObject();

  if (r.hasGfx) {
    const GfxResult& g = r.gfx;
    j.beginObject("graphics");
    j.kv("valid", g.valid);
    j.kv("complete", g.complete);
    j.kv("frames", g.frames);
    j.kv("seconds", g.seconds);
    j.kv("avgFps", g.avgFps);
    j.kv("medianFps", g.medianFps);
    j.kv("low1PercentFps", g.p1LowFps);
    j.kv("low0.1PercentFps", g.p01LowFps);
    j.kv("minFps", g.minFps);
    j.kv("maxFps", g.maxFps);
    j.kv("avgFrameMs", g.avgFrameMs);
    j.kv("p99FrameMs", g.p99FrameMs);
    j.kv("maxFrameMs", g.maxFrameMs);
    j.kv("cpuSimMs", g.msSim);
    j.kv("cpuListsMs", g.msLists);
    j.kv("cpuRenderMs", g.msRender);
    j.kv("gpuMs", g.msGpu);
    j.kv("gpuTimingValid", g.gpuTimingValid);
    j.kv("boundBy", g.boundBy);
    j.kv("drawCallsPerFrame", g.drawCalls, 1);
    j.kv("megaTrianglesPerFrame", g.trianglesM);
    j.kv("instancesPerFrame", g.instances, 0);
    j.kv("lightsPerFrame", g.lights, 1);
    j.kv("particlesPerFrame", g.particles, 0);
    j.kv("simChecksum", hex64(g.checksum));
    j.beginArray("shots");
    for (int i = 0; i < g.shotCount; i++) {
      j.beginObject();
      j.kv("index", i);
      j.kv("name", Director::shotInfo(i).nameEn);
      j.kv("frames", g.shots[i].frames);
      j.kv("avgFps", g.shots[i].avgFps);
      j.kv("low1PercentFps", g.shots[i].lowFps);
      j.kv("gpuMs", g.shots[i].gpuMs);
      j.endObject();
    }
    j.endArray();
    j.beginArray("fpsChart", true);
    for (float f : g.fpsChart) j.num((double)f, 1);
    j.endArray();
    j.endObject();
  }

  if (r.hasCpu) {
    const CpuResult& c = r.cpu;
    j.beginObject("cpu");
    j.kv("valid", c.valid);
    j.kv("threads", c.threads);
    j.kv("agentUpdatesPerSecondMulti", c.throughputMulti, 0);
    j.kv("agentUpdatesPerSecondSingle", c.throughputSingle, 0);
    j.kv("scaling", c.scaling);
    j.kv("efficiency", c.efficiency);
    j.kv("utilisation", c.utilisation);
    j.kv("deterministic", c.deterministic);
    j.kv("multiSeconds", c.multi.seconds);
    j.kv("singleSeconds", c.single.seconds);
    j.kv("multiMsPerTick", c.multi.msTick);
    j.kv("singleMsPerTick", c.single.msTick);
    j.kv("multiTicks", c.multi.ticks);
    j.kv("singleTicks", c.single.ticks);
    j.kv("multiChecksum", hex64(c.multi.checksum));
    j.kv("singleChecksum", hex64(c.single.checksum));
    j.beginArray("threadBusy", true);
    for (float b : c.threadBusy) j.num((double)b, 3);
    j.endArray();
    j.beginObject("multiBreakdownMs");
    j.kv("hash", c.multi.msHash);
    j.kv("zombies", c.multi.msZombies);
    j.kv("defenders", c.multi.msDefenders);
    j.kv("resolve", c.multi.msResolve);
    j.kv("particles", c.multi.msParticles);
    j.kv("animationAndLists", c.multi.msBuild);
    j.endObject();
    j.beginObject("singleBreakdownMs");
    j.kv("hash", c.single.msHash);
    j.kv("zombies", c.single.msZombies);
    j.kv("defenders", c.single.msDefenders);
    j.kv("resolve", c.single.msResolve);
    j.kv("particles", c.single.msParticles);
    j.kv("animationAndLists", c.single.msBuild);
    j.endObject();
    j.endObject();
  }

  j.beginArray("notes");
  for (const std::string& n : r.env.notes) j.str(n);
  j.endArray();
  j.endObject();
  std::string s = j.text();
  s += '\n';
  return s;
}

}  // namespace ob

namespace ob {

std::string summaryText(const BenchResult& r) {
  char b[512];
  std::string t;
  auto add = [&](const char* fmtStr, auto... a) {
    std::snprintf(b, sizeof b, fmtStr, a...);
    t += b;
  };
  const Preset* pr = presetByKey(r.env.presetKey.c_str());
  add("Outbreak Bench %s [%s]\n", r.env.benchVersion.c_str(), pr ? pr->nameEn : r.env.presetKey.c_str());
  if (r.overall > 0) add("総合スコア %d\n", r.overall);
  if (r.hasGfx) {
    if (r.gfx.valid) add("グラフィックス %d  (平均 %.1f fps / 1%%LOW %.1f fps / %s)\n", r.gfx.score, r.gfx.avgFps, r.gfx.p1LowFps, r.gfx.boundBy);
    else add("グラフィックス 無効（%u フレームで中断）\n", r.gfx.frames);
  }
  if (r.hasCpu && r.cpu.valid)
    add("CPU マルチ %d / シングル %d  (%d スレッド, スケーリング %.2f×, 結果の一致 %s)\n", r.cpu.scoreMulti, r.cpu.scoreSingle, r.cpu.threads, r.cpu.scaling,
        r.cpu.deterministic ? "OK" : "NG");
  const SysInfo& s = r.sys;
  std::string dev = s.deviceVendor.empty() ? s.deviceModel : s.deviceVendor + " " + s.deviceModel;
  if (!dev.empty()) t += "端末: " + dev + "\n";
  const std::string soc = s.socModel.empty() ? std::string() : (s.socVendor.empty() ? s.socModel : s.socVendor + " " + s.socModel);
  t += "CPU: " + (soc.empty() ? "" : soc + " / ") + (s.cpuBrand.empty() ? s.cpuVendor : s.cpuBrand) + "\n";
  if (!s.clusterSummary.empty()) t += "コア構成: " + s.clusterSummary + "\n";
  t += "GPU: " + r.env.gpuName + " (" + r.env.gpuDriver + ")\n";
  t += "OS: " + s.osName + "\n";
  add("内部解像度 %ux%u\n", r.env.internalW, r.env.internalH);
  for (const std::string& n : r.env.notes) t += "※ " + n + "\n";
  return t;
}

}  // namespace ob
