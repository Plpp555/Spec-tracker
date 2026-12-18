// Outbreak Bench - common definitions (platform detection, logging, basic types)
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#if defined(_WIN32)
#define OB_WINDOWS 1
#elif defined(__ANDROID__)
#define OB_ANDROID 1
#elif defined(__linux__)
#define OB_LINUX 1
#endif

#if defined(_MSC_VER)
#define OB_FORCEINLINE __forceinline
#define OB_NOINLINE __declspec(noinline)
#else
#define OB_FORCEINLINE inline __attribute__((always_inline))
#define OB_NOINLINE __attribute__((noinline))
#endif

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#define OB_ARCH_X86 1
#if defined(__x86_64__) || defined(_M_X64)
#define OB_ARCH_NAME "x86_64"
#else
#define OB_ARCH_NAME "x86"
#endif
#elif defined(__aarch64__) || defined(_M_ARM64)
#define OB_ARCH_ARM 1
#define OB_ARCH_NAME "arm64"
#elif defined(__arm__) || defined(_M_ARM)
#define OB_ARCH_ARM 1
#define OB_ARCH_NAME "armv7"
#else
#define OB_ARCH_NAME "unknown"
#endif

namespace ob {

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using i8 = int8_t;
using i16 = int16_t;
using i32 = int32_t;
using i64 = int64_t;

enum class LogLevel { Info, Warn, Error };

// Logging goes to stdout/stderr (desktop), logcat (Android) and an in-memory tail used by the UI.
#if defined(__MINGW32__)
#define OB_PRINTF_FORMAT(a, b) __attribute__((format(gnu_printf, a, b)))  // with __USE_MINGW_ANSI_STDIO (see CMakeLists.txt)
#elif defined(__GNUC__)
#define OB_PRINTF_FORMAT(a, b) __attribute__((format(printf, a, b)))
#else
#define OB_PRINTF_FORMAT(a, b)
#endif
void logf(LogLevel lvl, const char* fmt, ...) OB_PRINTF_FORMAT(2, 3);
// fatal() logs the message and throws FatalError (unrecoverable errors: failed Vulkan calls, broken invariants).  The
// application catches it at the top of its main loop, reports the message and exits cleanly.
class FatalError : public std::runtime_error {
 public:
  explicit FatalError(const std::string& m) : std::runtime_error(m) {}
};
[[noreturn]] void fatal(const char* fmt, ...) OB_PRINTF_FORMAT(1, 2);
const std::vector<std::string>& logTail();

#define OB_LOG(...) ::ob::logf(::ob::LogLevel::Info, __VA_ARGS__)
#define OB_WARN(...) ::ob::logf(::ob::LogLevel::Warn, __VA_ARGS__)
#define OB_ERR(...) ::ob::logf(::ob::LogLevel::Error, __VA_ARGS__)
#define OB_CHECK(cond)                                                          \
  do {                                                                          \
    if (!(cond)) ::ob::fatal("Check failed: %s (%s:%d)", #cond, __FILE__, __LINE__); \
  } while (0)

// Monotonic clock in seconds.
double nowSeconds();

template <class T, size_t N>
constexpr size_t countof(const T (&)[N]) {
  return N;
}

}  // namespace ob
