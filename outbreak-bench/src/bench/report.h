// Outbreak Bench - result record and JSON report.
#pragma once

#include "bench/cpu_test.h"
#include "bench/gfx_test.h"
#include "bench/score.h"
#include "core/sysinfo.h"

namespace ob {

struct BenchEnv {
  std::string benchVersion = kBenchVersion;
  std::string timestamp;  // UTC, ISO 8601
  std::string presetKey;
  u32 internalW = 0, internalH = 0, windowW = 0, windowH = 0;
  std::string gpuName, gpuVendor, gpuDriver, gpuApi;
  u32 gpuVendorId = 0, gpuDeviceId = 0;
  u64 gpuLocalMB = 0;
  bool unifiedMemory = false;
  std::string presentMode;  // "FIFO", "MAILBOX", "IMMEDIATE", "offscreen"
  std::string buildInfo;
  bool validation = false;
  int threads = 1;
  std::vector<std::string> notes;  // anything that makes the run less comparable (debug build, validation layers, ...)
};

struct BenchResult {
  BenchEnv env;
  SysInfo sys;
  bool hasGfx = false, hasCpu = false;
  GfxResult gfx;
  CpuResult cpu;
  int overall = 0;  // only when both parts were run
  void finalizeScores();
};

std::string timestampUtc();
std::string toJson(const BenchResult& r);
// Human readable summary (UTF-8, several lines) for sharing / pasting: scores, key statistics and the system.
std::string summaryText(const BenchResult& r);
// "20250131_174502" style stamp for file names
std::string timestampForFile();

}  // namespace ob
