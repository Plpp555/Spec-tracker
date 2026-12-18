#include "bench/presets.h"

#include <cstring>

namespace ob {

namespace {

RenderConfig makeRender(u32 w, u32 h, u32 shadow, u32 maxInst, u32 maxPart, u32 maxLines, u32 rain, int bloom) {
  RenderConfig c;
  c.width = w;
  c.height = h;
  c.shadowSize = shadow;
  c.maxInstances = maxInst;
  c.maxBones = maxInst * 18u;
  c.maxParticles = maxPart;
  c.maxLines = maxLines;
  c.maxCones = 64;
  c.maxUiVertices = 65536;
  c.rainInstances = rain;
  c.bloomLevels = bloom;
  c.shadowFar = 160.f;
  return c;
}

SimConfig makeSim(u32 zombies, u32 particles, u32 corpses, float fx, float stream) {
  SimConfig s;
  s.seed = 1;
  s.zombieMax = zombies;
  s.jsdf = 36;  // the defenders are identical in every preset: the camera work is written for this line-up
  s.vigilantes = 42;
  s.particleMax = particles;
  s.corpseMax = corpses;
  s.fxScale = fx;
  s.streamPerSecond = stream;
  s.heliAndEvents = true;
  return s;
}

const Preset kPresets[kPresetCount] = {
    {PresetId::Lite, "lite", "Lite", "ライト", "1280x536 / 影1024 / 群衆1000体 - 低性能端末向け",
     makeRender(1280, 536, 1024, 6144, 24000, 3072, 2500, 4), makeSim(1000, 24000, 300, 0.7f, 12.f),
     {20000, 20, 1500, 240}},
    {PresetId::Standard, "standard", "Standard", "スタンダード", "1920x804 / 影2048 / 群衆1800体 - 基準設定",
     makeRender(1920, 804, 2048, 8192, 40000, 4096, 5000, 5), makeSim(1800, 40000, 450, 1.0f, 18.f),
     {45000, 20, 2400, 240}},
    {PresetId::Extreme, "extreme", "Extreme", "エクストリーム", "2560x1072 / 影4096 / 群衆4200体 - ハイエンド向け",
     makeRender(2560, 1072, 4096, 12288, 100000, 8192, 9000, 5), makeSim(4200, 100000, 900, 1.4f, 34.f),
     {120000, 20, 1800, 180}},
};

}  // namespace

const Preset& preset(PresetId id) { return kPresets[(int)id]; }
const Preset& preset(int index) { return kPresets[index < 0 ? 0 : (index >= kPresetCount ? kPresetCount - 1 : index)]; }

const Preset* presetByKey(const char* key) {
  if (!key) return nullptr;
  for (const Preset& p : kPresets)
    if (std::strcmp(p.key, key) == 0) return &p;
  return nullptr;
}

}  // namespace ob
