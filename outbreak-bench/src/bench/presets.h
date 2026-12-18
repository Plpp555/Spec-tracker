// Outbreak Bench - quality presets.
//
// A preset only changes *how much* is simulated and rendered (internal resolution, shadow map size, crowd size, particle
// density).  It never changes which passes, shaders or code paths run, so every device executes the same workload.
// Scores are comparable only between runs of the same benchmark version and the same preset.
#pragma once

#include "gfx/renderer.h"
#include "sim/sim.h"

namespace ob {

constexpr const char* kBenchName = "Outbreak Bench";
// Bump when the workload (scene, camera work, simulation, shaders) or the score formulas change.
constexpr const char* kBenchVersion = "1.0";

enum class PresetId { Lite = 0, Standard = 1, Extreme = 2 };
constexpr int kPresetCount = 3;

struct CpuTestSpec {
  u32 zombies;      // size of the crowd (SimConfig::zombieMax)
  u32 warmupTicks;  // untimed ticks before every pass (lets the scheduler / DVFS settle)
  u32 ticks;        // timed ticks of the multi-core pass
  u32 singleTicks;  // timed ticks of the single-core pass (the first ticks of the same scenario)
};

struct Preset {
  PresetId id;
  const char* key;     // command line / settings key
  const char* nameEn;
  const char* nameJa;
  const char* descJa;  // one line description for the menu
  RenderConfig render;
  SimConfig sim;
  CpuTestSpec cpu;
};

const Preset& preset(PresetId id);
const Preset& preset(int index);
// returns nullptr when the key is unknown
const Preset* presetByKey(const char* key);

}  // namespace ob
