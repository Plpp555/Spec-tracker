#include "core/jobs.h"
#include "core/mathx.h"

#include <chrono>

#if defined(OB_WINDOWS)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <intrin.h>
#else
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#if defined(OB_ARCH_X86) && !defined(_MSC_VER)
#include <emmintrin.h>
#endif

namespace ob {

static OB_FORCEINLINE void cpuRelax() {
#if defined(_MSC_VER)
#if defined(OB_ARCH_X86)
  _mm_pause();
#else
  __yield();
#endif
#elif defined(OB_ARCH_X86)
  _mm_pause();
#elif defined(OB_ARCH_ARM)
  __asm__ __volatile__("yield" ::: "memory");
#endif
}

static thread_local bool tlsInJob = false;
static thread_local u32 tlsThreadIndex = 0;

u32 JobSystem::currentThreadIndex() { return tlsThreadIndex; }

int availableLogicalCores() {
#if defined(OB_WINDOWS)
  DWORD n = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
  return n > 0 ? (int)n : 1;
#else
  cpu_set_t set;
  CPU_ZERO(&set);
  if (sched_getaffinity(0, sizeof(set), &set) == 0) {
    int n = CPU_COUNT(&set);
    if (n > 0) return n;
  }
  long n = sysconf(_SC_NPROCESSORS_ONLN);
  return n > 0 ? (int)n : 1;
#endif
}

struct JobSystem::Batch {
  RangeFn fn;
  void* ctx;
  u32 count;
  u32 grain;
  u32 chunks;
  u32 maxThreads;
  alignas(64) std::atomic<u32> next;
  alignas(64) std::atomic<u32> done;
};

JobSystem::JobSystem() = default;
JobSystem::~JobSystem() { stop(); }

static void configureWorkerThread(int idx, int total) {
#if defined(OB_WINDOWS)
  // Spread threads over processor groups when the machine has more than 64 logical processors.
  WORD groups = GetActiveProcessorGroupCount();
  if (groups > 1) {
    DWORD per = 0;
    DWORD all = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    // pick the group in proportion to the processors it holds
    DWORD acc = 0;
    DWORD want = (DWORD)((u64)idx * all / (u64)(total > 0 ? total : 1));
    for (WORD g = 0; g < groups; g++) {
      per = GetActiveProcessorCount(g);
      if (want < acc + per || g + 1 == groups) {
        GROUP_AFFINITY ga = {};
        ga.Group = g;
        ga.Mask = per >= 64 ? ~(KAFFINITY)0 : (((KAFFINITY)1 << per) - 1);
        SetThreadGroupAffinity(GetCurrentThread(), &ga, nullptr);
        break;
      }
      acc += per;
    }
  }
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
  // Opt out of EcoQoS / power throttling so that hybrid and ARM CPUs run the workers at full speed.
  typedef struct { ULONG Version; ULONG ControlMask; ULONG StateMask; } PTS;
  PTS st = {1, 0x1 /*EXECUTION_SPEED*/, 0};
  using SetThreadInformationFn = BOOL(WINAPI*)(HANDLE, int, PVOID, ULONG);
  static auto fn = (SetThreadInformationFn)GetProcAddress(GetModuleHandleA("kernel32.dll"), "SetThreadInformation");
  if (fn) fn(GetCurrentThread(), 4 /*ThreadPowerThrottling*/, &st, sizeof(st));
#else
  (void)total;
  // Best effort: ask for a slightly higher priority. Silently ignored when the OS refuses.
  setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), -4);
  char name[16];
  snprintf(name, sizeof(name), "ob-worker-%d", idx);
  pthread_setname_np(pthread_self(), name);
#endif
}

void JobSystem::start(int totalThreads) {
  stop();
  int avail = availableLogicalCores();
  nThreads_ = totalThreads > 0 ? totalThreads : avail;
  if (nThreads_ < 1) nThreads_ = 1;
  active_ = nThreads_;
  quit_ = false;
  stats_.reset(new Stat[(size_t)nThreads_]);
  resetStats();
  tlsThreadIndex = 0;
  configureWorkerThread(0, nThreads_);
  for (int i = 1; i < nThreads_; i++) threads_.emplace_back([this, i] { workerMain(i); });
  OB_LOG("JobSystem: %d threads (logical cores available: %d)", nThreads_, avail);
}

void JobSystem::stop() {
  if (threads_.empty()) return;
  quit_ = true;
  epoch_.fetch_add(1);
  {
    std::lock_guard<std::mutex> lk(mu_);
  }
  cv_.notify_all();
  for (auto& t : threads_) t.join();
  threads_.clear();
}

void JobSystem::setActiveThreads(int n) { active_ = clampi(n, 1, nThreads_); }

void JobSystem::sleepUntilEpochChanges(u64 last) {
  std::unique_lock<std::mutex> lk(mu_);
  sleeping_.fetch_add(1);
  cv_.wait(lk, [&] { return epoch_.load() != last || quit_.load(); });
  sleeping_.fetch_sub(1);
}

void JobSystem::workerMain(int idx) {
  tlsThreadIndex = (u32)idx;
  configureWorkerThread(idx, nThreads_);
  u64 last = epoch_.load();
  for (;;) {
    u64 e;
    double spinStart = nowSeconds();
    int it = 0;
    while ((e = epoch_.load(std::memory_order_acquire)) == last && !quit_.load(std::memory_order_relaxed)) {
      cpuRelax();
      if ((++it & 63) == 0 && nowSeconds() - spinStart > 100e-6) {  // spin for 100 microseconds, then sleep
        sleepUntilEpochChanges(last);
        spinStart = nowSeconds();
      }
    }
    if (quit_.load()) return;
    last = e;
    inBatch_.fetch_add(1, std::memory_order_seq_cst);
    Batch* b = cur_.load(std::memory_order_seq_cst);
    if (b) work(b, (u32)idx);
    inBatch_.fetch_sub(1, std::memory_order_seq_cst);
  }
}

void JobSystem::work(Batch* b, u32 idx) {
  if (idx >= b->maxThreads) return;
  double t0 = 0.0;
  bool any = false;
  tlsInJob = true;
  for (;;) {
    u32 i = b->next.fetch_add(1, std::memory_order_relaxed);
    if (i >= b->chunks) break;
    if (!any) {
      any = true;
      t0 = nowSeconds();
    }
    u32 s = i * b->grain;
    u32 e = s + b->grain;
    if (e > b->count) e = b->count;
    b->fn(b->ctx, s, e, idx);
    b->done.fetch_add(1, std::memory_order_release);
  }
  tlsInJob = false;
  if (any) stats_[idx].busyNs.fetch_add((u64)((nowSeconds() - t0) * 1e9), std::memory_order_relaxed);
}

void JobSystem::run(u32 count, u32 grain, RangeFn fn, void* ctx) {
  if (count == 0) return;
  if (grain == 0) grain = 1;
  u32 chunks = (count + grain - 1) / grain;
  if (active_ <= 1 || chunks <= 1 || tlsInJob || threads_.empty()) {
    double t0 = nowSeconds();
    bool wasIn = tlsInJob;
    tlsInJob = true;
    fn(ctx, 0, count, tlsThreadIndex);
    tlsInJob = wasIn;
    if (stats_ && !wasIn) stats_[0].busyNs.fetch_add((u64)((nowSeconds() - t0) * 1e9), std::memory_order_relaxed);
    return;
  }
  Batch b;
  b.fn = fn;
  b.ctx = ctx;
  b.count = count;
  b.grain = grain;
  b.chunks = chunks;
  b.maxThreads = (u32)active_;
  b.next.store(0, std::memory_order_relaxed);
  b.done.store(0, std::memory_order_relaxed);
  cur_.store(&b, std::memory_order_seq_cst);
  epoch_.fetch_add(1, std::memory_order_seq_cst);
  if (sleeping_.load(std::memory_order_seq_cst) > 0) {
    {
      std::lock_guard<std::mutex> lk(mu_);
    }
    cv_.notify_all();
  }
  work(&b, 0);
  int spins = 0;
  while (b.done.load(std::memory_order_acquire) < chunks) {
    cpuRelax();
    if (++spins > 20000) {
      std::this_thread::yield();
      spins = 0;
    }
  }
  cur_.store(nullptr, std::memory_order_seq_cst);
  while (inBatch_.load(std::memory_order_seq_cst) != 0) cpuRelax();
}

void JobSystem::resetStats() {
  for (int i = 0; i < nThreads_; i++) stats_[i].busyNs.store(0);
  statsStart_ = nowSeconds();
}
double JobSystem::busySeconds(int t) const { return t >= 0 && t < nThreads_ ? stats_[t].busyNs.load() * 1e-9 : 0.0; }
double JobSystem::totalBusySeconds() const {
  double s = 0;
  for (int i = 0; i < nThreads_; i++) s += busySeconds(i);
  return s;
}
double JobSystem::statsWallSeconds() const { return nowSeconds() - statsStart_; }
double JobSystem::utilisation() const {
  double wall = statsWallSeconds();
  if (wall <= 0) return 0;
  double u = totalBusySeconds() / (wall * (double)active_);
  return u > 1.0 ? 1.0 : u;
}

JobSystem& jobs() {
  static JobSystem js;
  return js;
}

}  // namespace ob
