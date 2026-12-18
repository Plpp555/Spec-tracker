// Outbreak Bench - builds every model and registers it with the renderer.
#include "assets/models.h"

#include <algorithm>


namespace ob {

namespace {
struct Reg {
  u32 id;
  const char* name;
  u32 bones;
  float lod[3];
};

AABB boundsOf(const SkinMeshData& m) {
  AABB b;
  for (const SkinVertex& v : m.verts) b.expand(Vec3(v.px, v.py, v.pz));
  return b;
}
}  // namespace

void buildAllModels(Renderer& r, ModelLibrary* lib) {
  struct Job {
    u32 id;
    SkinMeshData lods[3];
    VehicleSpec spec;
  };
  std::vector<Job> jobsV(MODEL_COUNT);
  // the model generation itself runs in parallel on every core
  jobs().parallelFor(MODEL_COUNT, 1, [&](u32 begin, u32 end, u32) {
    for (u32 id = begin; id < end; id++) {
      Job& j = jobsV[id];
      j.id = id;
      for (int l = 0; l < 3; l++) {
        if (isHumanoid(id)) buildHumanoidLod(id, l, &j.lods[l]);
        else if (id >= MODEL_TANK && id <= MODEL_VAN) buildVehicleLod(id, l, &j.lods[l], l == 0 ? &j.spec : nullptr);
        else buildPropLod(id, l, &j.lods[l]);
      }
    }
  });

  for (u32 id = 0; id < MODEL_COUNT; id++) {
    Job& j = jobsV[id];
    ModelInfo& mi = lib->info[id];
    float lodDist[3];
    u32 bones = 1;
    const char* name = "model";
    static const char* kNames[MODEL_COUNT - MODEL_HUMANOID_END] = {"tank", "apc", "truck", "heli", "sedan", "taxi", "kei", "bus", "police", "van",
                                                                    "jersey", "sandbags", "cone", "crate", "drum", "tent", "searchlight", "generator"};
    if (isHumanoid(id)) {
      lodDist[0] = 22.f; lodDist[1] = 70.f; lodDist[2] = 1e9f;
      bones = B_COUNT;
      name = humanoidName(id);
      mi.weapon = humanoidWeapon(id);
    } else if (id >= MODEL_TANK && id <= MODEL_VAN) {
      lodDist[0] = 60.f; lodDist[1] = 150.f; lodDist[2] = 1e9f;
      name = kNames[id - MODEL_HUMANOID_END];
      bones = id == MODEL_TANK ? 4u : (id == MODEL_APC ? 3u : (id == MODEL_HELI ? 3u : 1u));
    } else {
      lodDist[0] = 35.f; lodDist[1] = 90.f; lodDist[2] = 1e9f;
      name = kNames[id - MODEL_HUMANOID_END];
    }
    mi.name = name;
    mi.bones = bones;
    AABB b = boundsOf(j.lods[0]);
    mi.center = b.center();
    mi.radius = length(b.extent());
    for (int l = 0; l < 3; l++) mi.triangles[l] = (u32)j.lods[l].indices.size() / 3;
    mi.mesh = r.addSkinnedMesh(name, j.lods, 3, lodDist, bones);
  }
  lib->tank = jobsV[MODEL_TANK].spec;
  lib->apc = jobsV[MODEL_APC].spec;
  lib->truck = jobsV[MODEL_TRUCK].spec;
  lib->heli = jobsV[MODEL_HELI].spec;
  r.uploadSkinnedMeshes();
}

}  // namespace ob
