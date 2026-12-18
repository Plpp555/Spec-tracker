// Outbreak Bench - catalogue of all procedurally generated models.
#pragma once

#include <vector>

#include "assets/mesh_builder.h"
#include "assets/rig.h"
#include "gfx/renderer.h"

namespace ob {

enum ModelId : u16 {
  // zombies (adult civilians)
  MODEL_Z_SALARYMAN = 0,
  MODEL_Z_OFFICE,
  MODEL_Z_CASUAL_M,
  MODEL_Z_CASUAL_F,
  MODEL_Z_WORKER,
  MODEL_Z_CHEF,
  MODEL_Z_COURIER,
  MODEL_Z_ELDER,
  // Japan Ground Self-Defense Force
  MODEL_JSDF_RIFLE,
  MODEL_JSDF_LMG,
  MODEL_JSDF_OFFICER,
  // armed neighbourhood watch (自警団)
  MODEL_VIG_SHOTGUN,
  MODEL_VIG_RIFLE,
  MODEL_VIG_LEADER,
  MODEL_HUMANOID_END,
  // vehicles
  MODEL_TANK = MODEL_HUMANOID_END,
  MODEL_APC,
  MODEL_TRUCK,
  MODEL_HELI,
  MODEL_CAR_SEDAN,
  MODEL_CAR_TAXI,
  MODEL_CAR_KEI,
  MODEL_BUS,
  MODEL_POLICE,
  MODEL_VAN,
  // props
  MODEL_JERSEY,
  MODEL_SANDBAGS,
  MODEL_CONE,
  MODEL_CRATE,
  MODEL_DRUM,
  MODEL_TENT,
  MODEL_SEARCHLIGHT,
  MODEL_GENERATOR,
  MODEL_COUNT
};

inline bool isHumanoid(u32 id) { return id < MODEL_HUMANOID_END; }
inline bool isZombieModel(u32 id) { return id <= MODEL_Z_ELDER; }
inline bool isJsdfModel(u32 id) { return id >= MODEL_JSDF_RIFLE && id <= MODEL_JSDF_OFFICER; }
inline bool isVigilanteModel(u32 id) { return id >= MODEL_VIG_SHOTGUN && id <= MODEL_VIG_LEADER; }

struct ModelInfo {
  const char* name = "";
  u32 mesh = 0;          // renderer mesh id
  u32 bones = 1;
  WeaponType weapon = W_NONE;
  float radius = 1.f;    // bounding radius at scale 1 (centred on 'center')
  Vec3 center;
  u32 triangles[3] = {0, 0, 0};
};

// Hard point descriptions for vehicles (model space)
struct VehicleSpec {
  Vec3 muzzle;        // main gun muzzle in turret/gun bone space (bind pose)
  Vec3 turretPivot;   // pivot of the turret
  Vec3 gunPivot;      // elevation pivot
  Vec3 lightPos;      // headlight / searchlight position
  float length = 4, width = 2, height = 1.5f;
};

struct ModelLibrary {
  ModelInfo info[MODEL_COUNT];
  VehicleSpec tank, apc, truck, heli;
  const ModelInfo& operator[](u32 id) const { return info[id]; }
};

// Builds every model and registers it with the renderer.
void buildAllModels(Renderer& r, ModelLibrary* lib);

// individual builders ------------------------------------------------------------------------------
const char* humanoidName(u32 modelId);
WeaponType humanoidWeapon(u32 modelId);
void buildHumanoidLod(u32 modelId, int lod, SkinMeshData* out);
void buildVehicleLod(u32 modelId, int lod, SkinMeshData* out, VehicleSpec* spec);
void buildPropLod(u32 modelId, int lod, SkinMeshData* out);

}  // namespace ob
