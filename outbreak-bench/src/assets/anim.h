// Outbreak Bench - procedural character animation. Poses are evaluated analytically (no clips), so the animation
// cost scales with the number of visible characters and is identical on every CPU.
#pragma once

#include "assets/rig.h"
#include "core/mathx.h"

namespace ob {

enum Gait : u8 {
  G_IDLE = 0,
  G_WALK,
  G_RUN,
  G_SHAMBLE,
  G_ZRUN,
  G_ATTACK,
  G_AIM,      // standing, weapon shouldered
  G_KNEEL,    // kneeling, weapon shouldered
  G_DEAD,
  G_CRAWL,    // wounded zombie crawling
  G_STAGGER,  // hit reaction
  G_COUNT
};

struct AnimParams {
  u8 gait = G_IDLE;
  u8 weapon = W_NONE;
  float phase = 0.f;      // cycle phase [0,1)
  float speed = 0.f;      // m/s (scales stride)
  float t = 0.f;          // time in the current state
  float lean = 0.f;       // forward lean (rad)
  float sway = 0.f;       // personality: head tilt and body sway (rad)
  float aimYaw = 0.f;     // torso twist towards the target (rad, relative to the body)
  float aimPitch = 0.f;   // weapon pitch (rad, positive = up)
  float aimBlend = 1.f;   // 0 = low ready .. 1 = shouldered
  float recoil = 0.f;     // 0..1
  float armsUp = 0.f;     // zombie arm elevation
  float fall = 0.f;       // G_DEAD: 0..1
  u32 seed = 0;
};

// out[B_COUNT]: skin matrices (model space) for the 18 bones
void evaluatePose(const AnimParams& p, Mat34* out);

// shortest arc rotation taking unit vector a to unit vector b
Quat qfromTo(Vec3 a, Vec3 b);

// world position of the weapon muzzle in model space for the given aim (used by the simulation to spawn tracers)
Vec3 muzzleOffsetModel(const AnimParams& p);

}  // namespace ob
