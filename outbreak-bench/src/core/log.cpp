#include <chrono>
#include <mutex>

#include "core/common.h"

#if defined(OB_ANDROID)
#include <android/log.h>
#elif defined(OB_WINDOWS)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ob {

static std::mutex g_logMutex;
static std::vector<std::string> g_tail;

double nowSeconds() {
  using clk = std::chrono::steady_clock;
  static const clk::time_point t0 = clk::now();
  return std::chrono::duration<double>(clk::now() - t0).count();
}

static void vlog(LogLevel lvl, const char* fmt, va_list ap) {
  char buf[2048];
  vsnprintf(buf, sizeof(buf), fmt, ap);
  std::lock_guard<std::mutex> lk(g_logMutex);
#if defined(OB_ANDROID)
  int prio = lvl == LogLevel::Info ? ANDROID_LOG_INFO : (lvl == LogLevel::Warn ? ANDROID_LOG_WARN : ANDROID_LOG_ERROR);
  __android_log_print(prio, "OutbreakBench", "%s", buf);
#else
  FILE* f = lvl == LogLevel::Error ? stderr : stdout;
  const char* tag = lvl == LogLevel::Info ? "" : (lvl == LogLevel::Warn ? "[warn] " : "[error] ");
  fprintf(f, "%s%s\n", tag, buf);
  fflush(f);
#if defined(OB_WINDOWS)
  OutputDebugStringA(tag);
  OutputDebugStringA(buf);
  OutputDebugStringA("\n");
#endif
#endif
  g_tail.emplace_back(buf);
  if (g_tail.size() > 64) g_tail.erase(g_tail.begin(), g_tail.begin() + 32);
}

void logf(LogLevel lvl, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vlog(lvl, fmt, ap);
  va_end(ap);
}

void fatal(const char* fmt, ...) {
  char msg[1024];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(msg, sizeof msg, fmt, ap);
  va_end(ap);
  logf(LogLevel::Error, "%s", msg);
  throw FatalError(msg);
}

const std::vector<std::string>& logTail() { return g_tail; }

}  // namespace ob
