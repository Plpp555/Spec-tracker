// Outbreak Bench - CPU test.
//
// Runs the crowd simulation (flow fields, neighbour search, combat, particles) plus the animation / render-list build
// of a very large zombie horde, without any rendering.  The workload is spread over *every* logical core of the device by
// the job system (dynamic chunk sharing, so fast and slow cores of a big.LITTLE / hybrid CPU are both kept busy).
//
// Two passes are measured on an identical, deterministic scenario:
//   * single core  (job system limited to one thread) - the first `singleTicks` ticks,
//   * all cores    - `ticks` ticks.
// The test is time-sliced (run() returns after a small time budget) so that the application keeps drawing its UI.
#pragma once

#include <memory>

#include "assets/city.h"
#include "bench/presets.h"
#include "sim/sim.h"

namespace ob {

struct CpuPass {
  u32 ticks = 0;             // timed ticks
  double seconds = 0;        // wall time of the timed ticks
  double agentUpdates = 0;   // sum over the timed ticks of (living zombies + living defenders)
  double instances = 0;      // sum of render instances produced by the list builder
  double msTick = 0;         // mean ms per tick (simulation + list build)
  double msHash = 0, msZombies = 0, msDefenders = 0, msResolve = 0, msParticles = 0, msBuild = 0;  // mean ms per tick
  u64 checksum = 0;          // simulation checksum after the last timed tick
};

struct CpuResult {
  bool valid = false;
  int threads = 1;           // threads used by the all-core pass
  CpuPass single, multi;
  // first `singleTicks` ticks of the all-core pass (the part that is comparable with the single core pass)
  double multiFirstSeconds = 0, multiFirstAgentUpdates = 0;
  u64 multiFirstChecksum = 0;
  double scaling = 1;        // speed-up of the all-core pass over the single core pass
  double efficiency = 1;     // scaling / threads
  double utilisation = 0;    // mean busy fraction of all threads inside the all-core pass (0..1)
  std::vector<float> threadBusy;  // per thread
  double throughputSingle = 0, throughputMulti = 0;  // agent updates per second
  bool deterministic = true; // single and all-core runs ended in the same simulation state
  int scoreSingle = 0, scoreMulti = 0;
  std::vector<float> tickMs;  // all-core pass: ms per tick (for the chart), decimated
};

class CpuTest {
 public:
  void start(const CityData* city, const ModelLibrary* lib, const Preset& preset);
  void abort();
  // Runs for about `budgetSeconds`; returns true once the test has finished (or was aborted).
  bool run(double budgetSeconds);

  bool finished() const { return phase_ == Phase::Done; }
  bool aborted() const { return aborted_; }
  float progress() const;
  const char* phaseName() const;      // UTF-8 (Japanese) description of the running phase
  int phaseIndex() const { return (int)phase_; }
  const CpuResult& result() const { return res_; }

  // live values for the UI
  const std::vector<float>& liveThreadBusy() const { return liveBusy_; }
  double liveTickMs() const { return liveTickMs_; }
  u32 liveAgents() const { return liveAgents_; }
  int liveThreads() const { return liveThreads_; }

 private:
  enum class Phase { Idle, InitSingle, WarmSingle, RunSingle, InitMulti, WarmMulti, RunMulti, Done };
  void initPass(bool multi);
  void tick(CpuPass* pass, bool timed);
  void finish();

  const CityData* city_ = nullptr;
  const ModelLibrary* lib_ = nullptr;
  Preset preset_{};
  Phase phase_ = Phase::Idle;
  bool aborted_ = false;
  std::unique_ptr<Sim> sim_;
  RenderLists lists_;
  RenderParams rp_;
  u32 done_ = 0;  // ticks done in the current phase
  CpuResult res_;
  double passSeconds_ = 0;  // accumulated timed wall time of the current pass
  // per-thread busy accounting of the all-core pass
  std::vector<double> busyAcc_, busyPrev_;
  double busyWall_ = 0;
  std::vector<float> liveBusy_;
  double liveTickMs_ = 0;
  u32 liveAgents_ = 0;
  int liveThreads_ = 1;
  std::vector<float> tickMsFull_;
};

}  // namespace ob
