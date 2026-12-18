// Outbreak Bench - score formulas.
//
// The scales are *not* calibrated against a reference device (no vendor specific tuning, no reference hardware): they are
// simply fixed constants, so a score is only meaningful relative to other scores of the same benchmark version and preset.
#pragma once

#include <algorithm>
#include <cmath>

namespace ob {

// Graphics: 100 points per frame per second of the cinematic run, 15 % of which come from the 1 % low, so that a stuttering
// device scores below a smooth one with the same average.
inline int gfxScore(double avgFps, double p1LowFps) { return (int)std::lround(100.0 * (0.85 * avgFps + 0.15 * std::min(p1LowFps, avgFps))); }

// CPU: simulation work units (agent updates: one zombie or defender advanced by one tick, including its animation) per
// second, divided by kCpuUnit.
constexpr double kCpuUnit = 1000.0;
inline int cpuScore(double agentUpdatesPerSecond) { return (int)std::lround(agentUpdatesPerSecond / kCpuUnit); }

// Overall: weighted harmonic mean (a weak part cannot be hidden by a strong one).
inline int overallScore(int graphics, int cpu) {
  if (graphics <= 0 || cpu <= 0) return 0;
  return (int)std::lround(1.0 / (0.7 / (double)graphics + 0.3 / (double)cpu));
}

}  // namespace ob
