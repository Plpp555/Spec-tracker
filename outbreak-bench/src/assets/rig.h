// Outbreak Bench - the shared 18 bone humanoid skeleton and weapon definitions.
// Model space: +Y up, +Z forward, character left = +X, feet at y = 0, about 1.75 m tall.
#pragma once

#include "core/mathx.h"

namespace ob {

enum Bone : u8 {
  B_PELVIS = 0,
  B_SPINE,
  B_CHEST,
  B_NECK,
  B_HEAD,
  B_L_UPPERARM,
  B_L_FOREARM,
  B_L_HAND,
  B_R_UPPERARM,
  B_R_FOREARM,
  B_R_HAND,
  B_L_THIGH,
  B_L_SHIN,
  B_L_FOOT,
  B_R_THIGH,
  B_R_SHIN,
  B_R_FOOT,
  B_WEAPON,
  B_COUNT
};

constexpr int kBoneParent[B_COUNT] = {-1, 0, 1, 2, 3, 2, 5, 6, 2, 8, 9, 0, 11, 12, 0, 14, 15, 2};

// bind pose joint positions (model space)
constexpr Vec3 kBindPos[B_COUNT] = {
    {0.f, 0.95f, 0.f},      // pelvis
    {0.f, 1.08f, 0.f},      // spine
    {0.f, 1.27f, 0.f},      // chest
    {0.f, 1.50f, 0.f},      // neck
    {0.f, 1.57f, 0.f},      // head
    {0.19f, 1.44f, 0.f},    // L upper arm (shoulder)
    {0.215f, 1.16f, 0.f},   // L forearm (elbow)
    {0.225f, 0.92f, 0.f},   // L hand (wrist)
    {-0.19f, 1.44f, 0.f},   // R upper arm
    {-0.215f, 1.16f, 0.f},  // R forearm
    {-0.225f, 0.92f, 0.f},  // R hand
    {0.09f, 0.93f, 0.f},    // L thigh (hip)
    {0.09f, 0.50f, 0.01f},  // L shin (knee)
    {0.09f, 0.08f, 0.f},    // L foot (ankle)
    {-0.09f, 0.93f, 0.f},   // R thigh
    {-0.09f, 0.50f, 0.01f}, // R shin
    {-0.09f, 0.08f, 0.f},   // R foot
    {0.f, 1.20f, 0.30f},    // weapon (right hand grip in weapon local space)
};

constexpr float kUpperArmLen = 0.28f, kForearmLen = 0.24f, kThighLen = 0.43f, kShinLen = 0.42f;

enum WeaponType : u8 { W_NONE = 0, W_RIFLE, W_LMG, W_SHOTGUN, W_HUNTING, W_PISTOL, W_COUNT };

// Weapon local frame: origin at the right hand grip, +Z along the barrel, +Y up.
struct WeaponDef {
  const char* name;
  Vec3 gripL;      // left hand support point
  Vec3 muzzle;
  Vec3 butt;       // shoulder contact point
  Vec3 eject;      // ejection port
  bool twoHanded;
  float fireInterval;  // seconds between shots (cyclic)
  int burst;           // shots per trigger pull
  float range;         // effective range (m)
  float spread;        // radians
  float damage;
  float muzzleFlash;   // light intensity
  float tracerEvery;   // tracer ratio
};

const WeaponDef& weaponDef(WeaponType t);

}  // namespace ob
