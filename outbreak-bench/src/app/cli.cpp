#include "app/cli.h"

#include <cstdlib>

namespace ob {

const char* commandLineHelp() {
  return "Outbreak Bench options:\n"
         "  --preset lite|standard|extreme   quality preset\n"
         "  --mode full|gfx|cpu|stress       what to run\n"
         "  --auto                           start the test right after boot\n"
         "  --exit                           quit when the automatic run is finished\n"
         "  --threads N                      worker threads (default: every logical core)\n"
         "  --gpu N                          Vulkan device index (default: automatic)\n"
         "  --loops N                        number of runs of the stress test (default 10)\n"
         "  --data DIR                       directory for settings and results\n"
         "  --validate                       enable the Vulkan validation layers\n"
         "  --headless                       render offscreen without a window\n"
         "  --size WxH                       window client size (Windows) / offscreen size (headless), default 1280x720\n"
         "  --fullscreen                     Windows: start in borderless fullscreen (F11 toggles)\n"
         "  --frames N                       testing: stop the film after N frames (no graphics score)\n"
         "  --shots DIR                      testing: write screenshots (headless: including the UI)\n"
         "  --shot-times t1,t2,...           testing: film times (seconds) of the screenshots\n"
         "  --help                           this text\n";
}

std::vector<std::string> splitArguments(const std::string& line) {
  std::vector<std::string> out;
  std::string cur;
  bool inQuote = false, have = false;
  for (char c : line) {
    if (c == '"') {
      inQuote = !inQuote;
      have = true;
    } else if ((c == ' ' || c == '\t') && !inQuote) {
      if (have) out.push_back(cur);
      cur.clear();
      have = false;
    } else {
      cur += c;
      have = true;
    }
  }
  if (have) out.push_back(cur);
  return out;
}

bool parseCommandLine(const std::vector<std::string>& args, AppOptions* opt, std::string* message) {
  for (size_t i = 0; i < args.size(); i++) {
    const std::string& a = args[i];
    auto next = [&](std::string* v) {
      if (i + 1 >= args.size()) {
        *message = "missing value for " + a;
        return false;
      }
      *v = args[++i];
      return true;
    };
    std::string v;
    if (a == "--help" || a == "-h" || a == "/?") {
      *message = commandLineHelp();
      return false;
    } else if (a == "--preset") {
      if (!next(&v)) return false;
      opt->preset = v;
    } else if (a == "--mode") {
      if (!next(&v)) return false;
      opt->mode = v;
    } else if (a == "--auto") {
      opt->autoRun = true;
    } else if (a == "--exit") {
      opt->exitWhenDone = true;
    } else if (a == "--threads") {
      if (!next(&v)) return false;
      opt->threads = std::atoi(v.c_str());
    } else if (a == "--gpu") {
      if (!next(&v)) return false;
      opt->gpu = std::atoi(v.c_str());
    } else if (a == "--loops") {
      if (!next(&v)) return false;
      opt->stressLoops = std::max(1, std::atoi(v.c_str()));
    } else if (a == "--data") {
      if (!next(&v)) return false;
      opt->dataDir = v;
    } else if (a == "--validate") {
      opt->validation = true;
    } else if (a == "--headless") {
      opt->headless = true;
    } else if (a == "--fullscreen") {
      opt->fullscreen = true;
    } else if (a == "--size") {
      if (!next(&v)) return false;
      unsigned w = 0, h = 0;
      if (std::sscanf(v.c_str(), "%ux%u", &w, &h) == 2 && w >= 320 && h >= 200) {
        opt->offscreenW = w;
        opt->offscreenH = h;
      }
    } else if (a == "--frames") {
      if (!next(&v)) return false;
      opt->maxFrames = (u32)std::max(0, std::atoi(v.c_str()));
    } else if (a == "--shots") {
      if (!next(&v)) return false;
      opt->screenshotDir = v;
    } else if (a == "--shot-times") {
      if (!next(&v)) return false;
      size_t p = 0;
      while (p < v.size()) {
        size_t q = v.find(',', p);
        if (q == std::string::npos) q = v.size();
        opt->shotTimes.push_back((float)std::atof(v.substr(p, q - p).c_str()));
        p = q + 1;
      }
    } else {
      *message = "unknown option " + a + "\n" + commandLineHelp();
      return false;
    }
  }
  return true;
}

}  // namespace ob
