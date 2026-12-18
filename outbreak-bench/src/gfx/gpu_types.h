// Outbreak Bench - structures shared between the CPU code and the GLSL shaders (layouts must match shaders/common.glsl).
#pragma once

#include "core/mathx.h"

namespace ob {

constexpr u32 kShadowCascades = 3;
constexpr u32 kClusterTile = 64;   // pixels
constexpr u32 kClusterZ = 24;      // exponential depth slices
constexpr u32 kClusterCap = 32;    // max lights stored per cluster
constexpr u32 kMaxLights = 768;
constexpr u32 kMaxBones = 24;      // per skinned mesh (all humanoids use 18)

// material ids for static geometry (StaticVertex::mat)
enum MatId : u8 {
  MAT_SOLID = 0,
  MAT_FACADE = 1,
  MAT_ASPHALT = 2,
  MAT_SIDEWALK = 3,
  MAT_CONCRETE = 4,
  MAT_METAL = 5,
  MAT_SIGN = 6,
  MAT_PAINT = 7,
  MAT_FOLIAGE = 8,
  MAT_EMISSIVE = 9,
  MAT_GLASS = 10,
  MAT_ROOF = 11,
  MAT_WIRE = 12,
  MAT_TILE = 13,
  MAT_RUBBER = 14,
};

// skin material slots (SkinVertex::slot)
enum SkinSlot : u8 {
  SLOT_SKIN = 0,
  SLOT_CLOTH1 = 1,   // primary clothing / vehicle body paint
  SLOT_CLOTH2 = 2,   // secondary clothing / secondary paint
  SLOT_HEAD = 3,     // headgear / hair / glass
  SLOT_GEAR = 4,     // vest, armour, tracks, tyres
  SLOT_METAL = 5,    // weapons, metal parts
  SLOT_ACCENT = 6,   // shoes, gloves, trims
  SLOT_EMISSIVE = 7  // lights, strobes
};

// instance flags (upper 16 bits of InstanceGPU::seedFlags)
enum InstFlags : u32 {
  INST_ZOMBIE = 1u << 0,    // pale skin, dirt and blood
  INST_BURNING = 1u << 1,
  INST_LIGHTS_ON = 1u << 2, // headlights / emissive slot active
  INST_CORPSE = 1u << 3,    // darkened
  INST_FLASH = 1u << 4,     // muzzle flash boost on weapon (emissive metal)
  INST_STROBE = 1u << 5,
  INST_WET = 1u << 6,
};

#pragma pack(push, 4)
struct StaticVertex {  // 32 bytes
  float px, py, pz;
  i8 nx, ny, nz, nw;
  float u, v;
  u8 r, g, b, ao;          // sRGB encoded albedo, baked ambient occlusion
  u8 mat, rough, emis, extra;
};
struct SkinVertex {  // 32 bytes
  float px, py, pz;
  i8 nx, ny, nz, nw;
  u8 r, g, b, emis;        // sRGB encoded base colour, emissive strength
  u8 bone[4];
  u8 weight[4];
  u8 slot, ao, rough, extra;  // extra bit0: JSDF camo, bit1: vehicle camo, bit2: rubber/track detail
};
struct InstanceGPU {  // 64 bytes
  float r0[4], r1[4], r2[4];
  u32 tint;
  u32 seedFlags;
  u32 boneOffset;
  float aux;
};
struct ParticleGPU {  // 32 bytes
  float x, y, z, size;
  u32 color;
  float rot;
  float stretch;
  u32 frameFlags;  // low 16: sprite index, high 16: flags (1 = flat on the ground)
};
struct LineGPU {  // 32 bytes
  float ax, ay, az, width;
  float bx, by, bz;
  u32 color;
};
struct UiVertex {  // 20 bytes
  float x, y, u, v;
  u32 color;
};
struct LightGPU {  // 48 bytes
  float pos[3], radius;
  float color[3], spotInner;  // spotInner >= 1.5 means point light, otherwise cos(inner cone)
  float dir[3], spotOuter;    // cos(outer cone)
};
struct FrameUBO {
  float view[16], proj[16], viewProj[16], prevViewProj[16], invViewProj[16];
  float cascadeVP[kShadowCascades][16];
  float cascadeSplits[4];  // x,y,z = view depth where cascade 0/1/2 ends, w = cascade count
  float camPos[4];         // xyz, w = time
  float sunDir[4];         // xyz direction towards the light, w = shadow strength
  float sunColor[4];       // rgb radiance, w = night factor
  float skyZenith[4];      // rgb, w = star intensity
  float skyHorizon[4];     // rgb, w = sun disc intensity
  float ambientSky[4];     // rgb, w = ambient scale
  float ambientGround[4];  // rgb
  float fogColor[4];       // rgb, w = density
  float fogParams[4];      // x = height falloff, y = base height, z = anisotropy, w = start distance
  float screen[4];         // width, height, 1/width, 1/height
  float cluster[4];        // gridX, gridY, gridZ, lightCount
  float clusterZ[4];       // near, far, A (slices per log2), B
  float weather[4];        // x = wetness, y = rain, z = exposure, w = lightning/flash
  float shadowParams[4];   // x = 1/mapSize, y = depth bias, z = normal bias, w = unused
  float misc[4];           // x = frame index, y = quality flags
};
#pragma pack(pop)

static_assert(sizeof(StaticVertex) == 32, "StaticVertex size");
static_assert(sizeof(SkinVertex) == 32, "SkinVertex size");
static_assert(sizeof(InstanceGPU) == 64, "InstanceGPU size");
static_assert(sizeof(ParticleGPU) == 32, "ParticleGPU size");
static_assert(sizeof(LineGPU) == 32, "LineGPU size");
static_assert(sizeof(UiVertex) == 20, "UiVertex size");
static_assert(sizeof(LightGPU) == 48, "LightGPU size");

}  // namespace ob
