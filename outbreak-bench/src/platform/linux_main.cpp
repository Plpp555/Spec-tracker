// Outbreak Bench - Linux entry point (headless, offscreen).  Used for continuous integration and for verifying the
// benchmark on machines without a display (software or hardware Vulkan).
#include <cstdio>

#include "app/app.h"
#include "app/cli.h"

int main(int argc, char** argv) {
  ob::AppOptions opt;
  opt.headless = true;
  opt.dataDir = "./outbreak-data";
  std::vector<std::string> args;
  for (int i = 1; i < argc; i++) args.push_back(argv[i]);
  std::string msg;
  if (!ob::parseCommandLine(args, &opt, &msg)) {
    std::fputs(msg.c_str(), stderr);
    return msg.rfind("Outbreak Bench options", 0) == 0 ? 0 : 2;
  }
  opt.headless = true;  // there is no window system code on this platform
  ob::App app;
  std::string err;
  if (!app.init(opt, &err)) {
    std::fprintf(stderr, "Initialisation failed: %s\n", err.c_str());
    return 1;
  }
  // The result screen's export button prints the summary (there is no clipboard here).
  app.setExportHandler(
      [](const std::string& text) {
        std::fputs(text.c_str(), stdout);
        std::fflush(stdout);
      },
      "概要を出力");
  while (app.frame()) {
  }
  const int code = app.exitCode();
  if (code != 0) std::fprintf(stderr, "%s\n", app.fatalMessage().c_str());
  app.shutdown();
  return code;
}
