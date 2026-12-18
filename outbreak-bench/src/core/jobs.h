// Outbreak Bench - work sharing job system.
//
// Design goals (vendor neutrality / full CPU utilisation):
//  * one worker per logical processor available to the process (every CPU vendor, every topology),
//  * chunks are handed out dynamically from a shared atomic counter, so fast cores (big/P cores) naturally take
//    more work than slow cores (LITTLE/E cores): no static partitioning, no assumptions about core layout,
//  * waiting workers spin for a fixed *time* (not a fixed instruction count) before sleeping, so wake-up behaviour
//    does not depend on how expensive the PAUSE/YIELD instruction of a given CPU is,
//  * per-thread busy time is tracked to report real CPU utilisation in the results.
#pragma once

#include <condition_variable>
#include <mutex>
#include <thread>
#include <type_traits>

#include "core/common.h"

namespace ob {

// Number of logical processors this process may run on (affinity / cpuset / processor groups aware).
int availableLogicalCores();

class JobSystem {
 public:
  using RangeFn = void (*)(void* ctx, u32 begin, u32 end, u32 thread);

  JobSystem();
  ~JobSystem();

  // totalThreads includes the calling thread (index 0). 0 = all logical cores.
  void start(int totalThreads = 0);
  void stop();
  int threadCount() const { return nThreads_; }

  // Limit how many threads take part in parallel loops (1 = strictly single threaded). Used by the CPU test.
  void setActiveThreads(int n);
  int activeThreads() const { return active_; }

  void run(u32 count, u32 grain, RangeFn fn, void* ctx);

  // f(begin, end, threadIndex)
  template <class F>
  void parallelFor(u32 count, u32 grain, F&& f) {
    auto thunk = [](void* c, u32 b, u32 e, u32 t) { (*static_cast<std::remove_reference_t<F>*>(c))(b, e, t); };
    run(count, grain, thunk, &f);
  }

  // Sensible grain: about 6 chunks per active thread, never smaller than minGrain.
  u32 autoGrain(u32 count, u32 minGrain = 1) const {
    u32 g = count / (u32)(active_ * 6 > 0 ? active_ * 6 : 1);
    return g < minGrain ? minGrain : g;
  }

  // Statistics
  void resetStats();
  double busySeconds(int thread) const;
  double totalBusySeconds() const;
  double statsWallSeconds() const;
  // average utilisation of all *active* threads since resetStats(), 0..1
  double utilisation() const;

  static u32 currentThreadIndex();

 private:
  struct Batch;
  struct alignas(64) Stat {
    std::atomic<u64> busyNs{0};
    char pad[56];
  };
  void workerMain(int idx);
  void work(Batch* b, u32 idx);
  void sleepUntilEpochChanges(u64 last);

  int nThreads_ = 1;
  int active_ = 1;
  std::vector<std::thread> threads_;
  std::unique_ptr<Stat[]> stats_;
  std::atomic<Batch*> cur_{nullptr};
  std::atomic<u64> epoch_{0};
  std::atomic<int> inBatch_{0};
  std::atomic<int> sleeping_{0};
  std::atomic<bool> quit_{false};
  std::mutex mu_;
  std::condition_variable cv_;
  double statsStart_ = 0.0;
};

JobSystem& jobs();

}  // namespace ob
