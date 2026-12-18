#include "assets/anim.h"

#include <cmath>

namespace ob {

Quat qfromTo(Vec3 a, Vec3 b) {
  float d = dot(a, b);
  if (d > 0.99999f) return Quat();
  if (d < -0.99999f) {
    Vec3 ax = absf(a.x) < 0.9f ? Vec3(1, 0, 0) : Vec3(0, 0, 1);
    ax = normalize(cross(a, ax));
    return Quat(ax.x, ax.y, ax.z, 0.f);
  }
  Vec3 c = cross(a, b);
  return qnormalize(Quat(c.x, c.y, c.z, 1.f + d));
}

namespace {

struct Skel {
  Quat rw[B_COUNT];
  Vec3 jw[B_COUNT];
};

OB_FORCEINLINE void fk(Skel& s, int b, Quat local) {
  int p = kBoneParent[b];
  s.rw[b] = qnormalize(s.rw[p] * local);
  s.jw[b] = s.jw[p] + qrotate(s.rw[p], kBindPos[b] - kBindPos[p]);
}

OB_FORCEINLINE void emit(const Skel& s, int b, Mat34* out) {
  Mat34 m = mat34FromQTS(s.rw[b], Vec3(0, 0, 0), 1.f);
  Vec3 rb = transformDir(m, kBindPos[b]);
  m.r[0][3] = s.jw[b].x - rb.x;
  m.r[1][3] = s.jw[b].y - rb.y;
  m.r[2][3] = s.jw[b].z - rb.z;
  out[b] = m;
}

// two bone IK for the arms: shoulder s, target t, pole hint; sets the world rotations/joints of upper arm, forearm, hand
void armIK(Skel& k, int bu, int bf, int bh, Vec3 target, Vec3 pole, Quat handRot) {
  const Vec3 S = k.jw[bu];
  Vec3 d = target - S;
  float dist = length(d);
  const float L1 = kUpperArmLen, L2 = kForearmLen;
  float dmax = (L1 + L2) * 0.999f, dmin = absf(L1 - L2) + 0.02f;
  Vec3 dir = d / std::max(dist, 1e-5f);
  float dd = clampf(dist, dmin, dmax);
  float cosA = clampf((L1 * L1 + dd * dd - L2 * L2) / (2.f * L1 * dd), -1.f, 1.f);
  float sinA = fsqrt(1.f - cosA * cosA);
  Vec3 pp = pole - dir * dot(pole, dir);
  pp = normalize(pp);
  Vec3 E = S + dir * (L1 * cosA) + pp * (L1 * sinA);
  Vec3 T = S + dir * dd;
  Vec3 bindUp = normalize(kBindPos[bf] - kBindPos[bu]);
  Vec3 bindFore = normalize(kBindPos[bh] - kBindPos[bf]);
  k.rw[bu] = qfromTo(bindUp, normalize(E - S));
  k.jw[bf] = E;
  k.rw[bf] = qfromTo(bindFore, normalize(T - E));
  k.jw[bh] = T;
  k.rw[bh] = handRot;
}

// relaxed arm (forward kinematics) with shoulder pitch/roll and elbow flexion
void armFK(Skel& k, int bu, int bf, int bh, float pitch, float roll, float elbow, float handPitch) {
  fk(k, bu, qX(pitch) * qZ(roll));
  fk(k, bf, qX(elbow));
  fk(k, bh, qX(handPitch));
}

struct LegAng {
  float hip, knee;
};

// vertical extent hip -> ankle
OB_FORCEINLINE float legDrop(float hip, float knee) { return kThighLen * fcos(hip) + kShinLen * fcos(hip + knee); }

}  // namespace

static void weaponFrame(const AnimParams& p, const Skel& k, Quat torsoRot, Vec3* origin, Quat* rot) {
  // weapon orientation from the aim direction (model space) and the shouldered / low ready blend
  const WeaponDef& wd = weaponDef((WeaponType)p.weapon);
  float pitch = lerpf(-0.55f, p.aimPitch, p.aimBlend);
  float yaw = p.aimYaw * (0.4f + 0.6f * p.aimBlend);
  (void)yaw;
  Vec3 aim = normalize(Vec3(fsin(p.aimYaw) * fcos(pitch), fsin(pitch), fcos(p.aimYaw) * fcos(pitch)));
  Quat wr = qlookRotation(aim, Vec3(0, 1, 0));
  // shoulder pocket (right shoulder) in torso space
  Vec3 shoulderR = k.jw[B_R_UPPERARM];
  Vec3 pocket = shoulderR + qrotate(torsoRot, Vec3(0.045f, lerpf(-0.14f, -0.035f, p.aimBlend), lerpf(0.10f, 0.115f, p.aimBlend)));
  float kick = p.recoil * 0.045f;
  Vec3 butt = wd.butt;
  Vec3 o = pocket - qrotate(wr, butt) - qrotate(wr, Vec3(0, 0, -kick));
  if (!wd.twoHanded) {  // pistol: held out in front with the right arm
    o = shoulderR + qrotate(torsoRot, Vec3(0.02f, -0.11f, 0.45f - kick));
  }
  *origin = o;
  *rot = wr;
}

void evaluatePose(const AnimParams& p, Mat34* out) {
  Skel k;
  const float tau = kTwoPi * p.phase;
  const float s = fsin(tau), c = fcos(tau);
  const bool armed = p.weapon != W_NONE;
  const float sway = p.sway;
  float hipL = 0, hipR = 0, kneeL = 0, kneeR = 0;
  float pelvisYaw = 0, pelvisRoll = 0, pelvisPitch = 0;
  float spinePitch = 0, chestYaw = 0, chestPitch = 0, chestRoll = 0, headPitch = 0, headYaw = 0, headRoll = 0;
  Vec3 rootOff(0, 0, 0);
  float stance = 0.f;  // knee bend of the standing pose
  float footSpread = 0.f;
  float armPitchL = 0, armPitchR = 0, armRollL = 0, armRollR = 0, elbowL = 0, elbowR = 0;
  bool aimPose = false;
  float legAmp = 0.f, kneeAmp = 0.f;

  switch (p.gait) {
    case G_IDLE: {
      float br = fsin(p.t * 1.9f + (float)(p.seed & 255)) * 0.02f;
      chestPitch = br;
      armPitchL = 0.05f; armPitchR = 0.05f;
      armRollL = -0.06f; armRollR = 0.06f;
      elbowL = 0.15f; elbowR = 0.15f;
      headYaw = fsin(p.t * 0.5f + (float)(p.seed & 63)) * 0.25f;
      break;
    }
    case G_WALK:
    case G_RUN: {
      bool run = p.gait == G_RUN;
      legAmp = run ? 0.85f : 0.42f;
      kneeAmp = run ? 1.25f : 0.62f;
      spinePitch = run ? 0.18f : 0.03f;
      float swing = run ? 0.95f : 0.45f;
      armPitchL = -s * swing * 0.9f - (run ? 0.3f : 0.f);
      armPitchR = s * swing * 0.9f - (run ? 0.3f : 0.f);
      elbowL = run ? 1.2f : 0.25f + 0.2f * std::max(0.f, -s);
      elbowR = run ? 1.2f : 0.25f + 0.2f * std::max(0.f, s);
      armRollL = -0.07f; armRollR = 0.07f;
      chestYaw = -s * (run ? 0.3f : 0.12f);
      pelvisYaw = s * (run ? 0.2f : 0.08f);
      pelvisRoll = c * 0.03f;
      chestRoll = -c * 0.03f;
      break;
    }
    case G_SHAMBLE:
    case G_ZRUN: {
      bool run = p.gait == G_ZRUN;
      legAmp = run ? 0.75f : 0.30f;
      kneeAmp = run ? 1.1f : 0.42f;
      spinePitch = p.lean * 0.5f;
      chestPitch = p.lean * 0.6f;
      pelvisYaw = s * (run ? 0.18f : 0.14f);
      chestYaw = -s * (run ? 0.25f : 0.2f) + sway * 0.4f;
      pelvisRoll = c * 0.07f + sway * 0.1f;
      chestRoll = -c * 0.06f + sway * 0.3f;
      headRoll = sway * 0.8f + 0.15f * s;
      headPitch = 0.15f + sway * 0.2f;
      headYaw = -chestYaw * 0.7f;
      float up = p.armsUp;
      armPitchL = lerpf(0.1f - s * 0.3f, -1.35f + 0.18f * s, up);
      armPitchR = lerpf(0.1f + s * 0.3f, -1.45f - 0.18f * s, up);
      armRollL = lerpf(-0.1f, -0.12f, up);
      armRollR = lerpf(0.1f, 0.18f, up);
      elbowL = lerpf(0.4f, 0.45f + 0.15f * s, up);
      elbowR = lerpf(0.4f, 0.55f - 0.15f * s, up);
      if (!run && (p.seed & 3) == 0) hipR *= 0.5f;  // one dragged leg variant is applied after the leg swing below
      break;
    }
    case G_ATTACK: {
      float lunge = 0.5f + 0.5f * fsin(p.t * 9.0f + (float)(p.seed & 15));
      spinePitch = 0.35f + 0.2f * lunge;
      chestPitch = 0.25f + 0.15f * lunge;
      headPitch = 0.4f;
      headRoll = sway;
      armPitchL = -1.2f - 0.5f * lunge;
      armPitchR = -1.2f - 0.5f * (1.f - lunge);
      elbowL = 0.3f + 0.5f * (1.f - lunge);
      elbowR = 0.3f + 0.5f * lunge;
      armRollL = -0.2f; armRollR = 0.2f;
      stance = 0.3f;
      footSpread = 0.08f;
      legAmp = 0.f;
      pelvisYaw = fsin(p.t * 4.5f) * 0.15f;
      break;
    }
    case G_AIM:
    case G_KNEEL: {
      aimPose = true;
      stance = p.gait == G_KNEEL ? 0.f : 0.12f + 0.03f * fsin(p.t * 1.3f);
      footSpread = 0.14f;
      spinePitch = 0.04f;
      chestYaw = p.aimYaw * 0.55f;
      pelvisYaw = p.aimYaw * 0.2f;
      chestPitch = -p.aimPitch * 0.3f;
      headPitch = -p.aimPitch * 0.6f + 0.05f;
      headYaw = p.aimYaw * 0.15f;
      break;
    }
    case G_DEAD: {
      // limp pose; the instance transform handles the fall itself
      float f = p.fall;
      float h1 = hashf(p.seed * 7u + 1u), h2 = hashf(p.seed * 7u + 2u), h3 = hashf(p.seed * 7u + 3u), h4 = hashf(p.seed * 7u + 4u);
      armPitchL = lerpf(-0.4f, -1.2f + 2.0f * h1, f);
      armPitchR = lerpf(-0.4f, -1.0f + 2.0f * h2, f);
      armRollL = lerpf(0.f, -0.8f + 0.6f * h3, f);
      armRollR = lerpf(0.f, 0.8f - 0.6f * h4, f);
      elbowL = lerpf(0.4f, 0.2f + 0.8f * h2, f);
      elbowR = lerpf(0.4f, 0.2f + 0.8f * h1, f);
      hipL = lerpf(0.f, -0.2f + 0.6f * h3, f);
      hipR = lerpf(0.f, -0.2f + 0.6f * h4, f);
      kneeL = lerpf(0.f, 0.1f + 0.7f * h1, f);
      kneeR = lerpf(0.f, 0.1f + 0.7f * h2, f);
      headRoll = (h3 - 0.5f) * 0.9f * f;
      headPitch = (h4 - 0.5f) * 0.6f * f;
      chestRoll = (h1 - 0.5f) * 0.3f * f;
      break;
    }
    case G_CRAWL: {
      // upper body held up on the arms, dragging the legs (instance is pitched forward by the caller)
      armPitchL = -0.9f + s * 0.6f;
      armPitchR = -0.9f - s * 0.6f;
      elbowL = 0.4f + 0.4f * std::max(0.f, -s);
      elbowR = 0.4f + 0.4f * std::max(0.f, s);
      hipL = 0.05f + 0.2f * s;
      hipR = 0.05f - 0.2f * s;
      kneeL = 0.2f;
      kneeR = 0.2f;
      headPitch = -0.6f;
      headRoll = sway;
      break;
    }
    case G_STAGGER: {
      float f = clampf(p.t * 4.0f, 0.f, 1.f);
      float k2 = 1.f - f;
      spinePitch = -0.45f * k2;
      chestPitch = -0.35f * k2;
      headPitch = -0.5f * k2;
      armPitchL = -0.9f * k2; armPitchR = -0.6f * k2;
      armRollL = -0.7f * k2; armRollR = 0.7f * k2;
      elbowL = 0.8f * k2; elbowR = 0.8f * k2;
      stance = 0.2f;
      footSpread = 0.1f;
      break;
    }
    default: break;
  }

  // walk cycle legs ----------------------------------------------------------------------------------------------------
  if (legAmp > 0.f) {
    float sl = s, sr = -s;
    float cl = c, cr = -c;
    hipL = -legAmp * sl;
    hipR = -legAmp * sr;
    kneeL = kneeAmp * std::max(0.f, cl) * 0.9f + 0.05f;
    kneeR = kneeAmp * std::max(0.f, cr) * 0.9f + 0.05f;
    if (p.gait == G_SHAMBLE && (p.seed & 3) == 0) {  // dragging leg
      hipR *= 0.45f;
      kneeR = 0.15f;
    }
  } else if (p.gait == G_AIM || p.gait == G_KNEEL || p.gait == G_ATTACK || p.gait == G_STAGGER || p.gait == G_IDLE) {
    // static stances
    if (p.gait == G_KNEEL) {
      hipL = -1.25f;   // left leg forward, foot flat
      kneeL = 1.35f;
      hipR = 0.15f;    // right knee on the ground
      kneeR = 1.75f;
    } else if (p.gait == G_AIM || p.gait == G_ATTACK || p.gait == G_STAGGER) {
      hipL = -0.22f - stance * 0.5f;
      hipR = 0.16f;
      kneeL = 0.15f + stance;
      kneeR = 0.12f + stance * 0.8f;
    }
  }

  // root / pelvis -------------------------------------------------------------------------------------------------------
  k.rw[B_PELVIS] = qEuler(pelvisPitch, pelvisYaw, pelvisRoll);
  float dropL = legDrop(hipL, kneeL), dropR = legDrop(hipR, kneeR);
  float stand = kThighLen + kShinLen;
  float pelvisY = kBindPos[B_PELVIS].y;
  if (p.gait == G_DEAD || p.gait == G_CRAWL) {
    pelvisY = kBindPos[B_PELVIS].y;
  } else if (p.gait == G_KNEEL) {
    // right knee on the ground: lower the pelvis until the right shin lies on the floor
    pelvisY = 0.65f;
  } else {
    float lowest = std::max(dropL, dropR);
    pelvisY = 0.08f + lowest + 0.02f;
    (void)stand;
  }
  k.jw[B_PELVIS] = Vec3(rootOff.x, pelvisY, rootOff.z);
  // spine, chest, neck, head
  fk(k, B_SPINE, qEuler(spinePitch, 0.f, 0.f));
  fk(k, B_CHEST, qEuler(chestPitch, chestYaw, chestRoll));
  fk(k, B_NECK, qEuler(headPitch * 0.4f, headYaw * 0.4f, headRoll * 0.3f));
  fk(k, B_HEAD, qEuler(headPitch * 0.6f, headYaw * 0.6f, headRoll * 0.7f));

  // legs: thighs hang from the pelvis, shins from the thighs; feet stay level
  {
    const float fs = footSpread;
    fk(k, B_L_THIGH, qEuler(hipL, 0.f, -fs));
    fk(k, B_L_SHIN, qX(kneeL));
    k.rw[B_L_FOOT] = qnormalize(k.rw[B_PELVIS] * qX(p.gait == G_KNEEL ? -0.2f : (p.gait == G_DEAD ? 0.3f : 0.f)));
    k.jw[B_L_FOOT] = k.jw[B_L_SHIN] + qrotate(k.rw[B_L_SHIN], kBindPos[B_L_FOOT] - kBindPos[B_L_SHIN]);
    fk(k, B_R_THIGH, qEuler(hipR, 0.f, fs));
    fk(k, B_R_SHIN, qX(kneeR));
    k.rw[B_R_FOOT] = qnormalize(k.rw[B_PELVIS] * qX(p.gait == G_KNEEL ? 0.9f : (p.gait == G_DEAD ? 0.3f : 0.f)));
    k.jw[B_R_FOOT] = k.jw[B_R_SHIN] + qrotate(k.rw[B_R_SHIN], kBindPos[B_R_FOOT] - kBindPos[B_R_SHIN]);
  }

  // arms and weapon -----------------------------------------------------------------------------------------------------
  const bool holdWeapon = armed && (p.gait == G_AIM || p.gait == G_KNEEL || p.gait == G_WALK || p.gait == G_RUN || p.gait == G_IDLE || p.gait == G_STAGGER);
  // shoulders first (they only depend on the chest)
  k.rw[B_L_UPPERARM] = k.rw[B_CHEST];
  k.jw[B_L_UPPERARM] = k.jw[B_CHEST] + qrotate(k.rw[B_CHEST], kBindPos[B_L_UPPERARM] - kBindPos[B_CHEST]);
  k.rw[B_R_UPPERARM] = k.rw[B_CHEST];
  k.jw[B_R_UPPERARM] = k.jw[B_CHEST] + qrotate(k.rw[B_CHEST], kBindPos[B_R_UPPERARM] - kBindPos[B_CHEST]);
  if (holdWeapon) {
    AnimParams wp = p;
    if (p.gait == G_WALK || p.gait == G_RUN || p.gait == G_IDLE) {
      wp.aimBlend = p.gait == G_IDLE ? 0.25f : 0.1f;
      wp.aimYaw = 0.f;
      wp.aimPitch = 0.f;
    }
    Vec3 wo;
    Quat wr;
    weaponFrame(wp, k, k.rw[B_CHEST], &wo, &wr);
    const WeaponDef& wd = weaponDef((WeaponType)p.weapon);
    k.rw[B_WEAPON] = wr;
    k.jw[B_WEAPON] = wo;
    Vec3 pole = qrotate(k.rw[B_CHEST], Vec3(0.25f, -1.0f, -0.2f));
    Vec3 poleL = qrotate(k.rw[B_CHEST], Vec3(-0.15f, -1.0f, -0.2f));
    Vec3 gripR = wo + qrotate(wr, Vec3(0, -0.01f, 0));
    // right hand: continue the forearm direction
    armIK(k, B_R_UPPERARM, B_R_FOREARM, B_R_HAND, gripR + qrotate(wr, Vec3(0, 0.045f, 0.0f)), Vec3(-poleL.x, poleL.y, poleL.z), k.rw[B_CHEST]);
    if (wd.twoHanded) {
      Vec3 gripL = wo + qrotate(wr, wd.gripL + Vec3(0, -0.02f, 0));
      armIK(k, B_L_UPPERARM, B_L_FOREARM, B_L_HAND, gripL + Vec3(0, 0.05f, 0), pole, k.rw[B_CHEST]);
    } else {
      armFK(k, B_L_UPPERARM, B_L_FOREARM, B_L_HAND, armPitchL, armRollL, elbowL, 0.f);
    }
  } else {
    armFK(k, B_L_UPPERARM, B_L_FOREARM, B_L_HAND, armPitchL, armRollL, elbowL, 0.f);
    armFK(k, B_R_UPPERARM, B_R_FOREARM, B_R_HAND, armPitchR, armRollR, elbowR, 0.f);
    if (armed) {  // weapon slung on the back (hidden pose) when the character is dead or attacking
      k.rw[B_WEAPON] = qnormalize(k.rw[B_CHEST] * qEuler(0.f, 0.f, 1.5f));
      k.jw[B_WEAPON] = k.jw[B_CHEST] + qrotate(k.rw[B_CHEST], Vec3(0.0f, 0.0f, -0.18f));
    } else {
      k.rw[B_WEAPON] = k.rw[B_CHEST];
      k.jw[B_WEAPON] = k.jw[B_CHEST];
    }
  }
  (void)aimPose;
  (void)holdWeapon;

  for (int b = 0; b < B_COUNT; b++) emit(k, b, out);
}

Vec3 muzzleOffsetModel(const AnimParams& p) {
  Mat34 m[B_COUNT];
  evaluatePose(p, m);
  const WeaponDef& wd = weaponDef((WeaponType)p.weapon);
  // the weapon bone's skin matrix maps bind (weapon local + bind position) to the posed location
  return transformPoint(m[B_WEAPON], wd.muzzle + kBindPos[B_WEAPON]);
}

}  // namespace ob
