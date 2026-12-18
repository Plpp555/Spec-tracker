// Outbreak Bench - simulation update: crowd AI (parallel), defenders (parallel), ordered combat resolution, scripted events.
#include "sim/sim.h"
#include <cstdlib>

namespace ob {

namespace {
inline float rnd(u32 a, u32 b) { return hashf2(a, b); }
constexpr float kGravity = 9.8f;
constexpr float kLineZ = 25.0f;

inline bool isAliveZ(u8 s) { return s == AS_MOVE || s == AS_ATTACK || s == AS_STAGGER || s == AS_CRAWL; }
inline float stepToward(float cur, float tgt, float maxStep) {
  float d = tgt - cur;
  return d > maxStep ? cur + maxStep : (d < -maxStep ? cur - maxStep : tgt);
}
}  // namespace

// ------------------------------------------------------------------------------------------------------------------
void Sim::step(float dt) {
  dt_ = dt;
  const double t0 = nowSeconds();
  tick_++;
  time_ += dt;
  stats_.shotsThisTick = 0;
  stats_.killsThisTick = 0;
  shotQueue_.clear();
  fxBudgetBlood_ = 40;
  fxBudgetMiss_ = 40;

  rebuildHashes();
  const double t1 = nowSeconds();
  scriptTick();
  updateZombies();
  const double t2 = nowSeconds();
  updateDefenders();
  const double t3 = nowSeconds();
  collectShots();
  updateGunPosts();
  resolveBites();
  resolveShots();
  updateVehicles();
  // delayed explosions
  for (size_t i = 0; i < pendingEx_.size();) {
    pendingEx_[i].delay -= dt;
    if (pendingEx_[i].delay <= 0.f) {
      explode(pendingEx_[i].p, pendingEx_[i].radius);
      pendingEx_.erase(pendingEx_.begin() + (long)i);
    } else {
      i++;
    }
  }
  spawnStream(dt);
  const double t4 = nowSeconds();
  updateParticles();
  const double t5 = nowSeconds();
  flash_ = std::max(0.f, flash_ - dt * 1.6f);
  for (size_t i = 0; i < shakes_.size();) {
    shakes_[i].age += dt;
    if (shakes_[i].age > 0.9f) shakes_.erase(shakes_.begin() + (long)i);
    else i++;
  }
  stats_.msHash = (t1 - t0) * 1000.0;
  stats_.msZombies = (t2 - t1) * 1000.0;
  stats_.msDefenders = (t3 - t2) * 1000.0;
  stats_.msResolve = (t4 - t3) * 1000.0;
  stats_.msParticles = (t5 - t4) * 1000.0;
  stats_.msSim = (t5 - t0) * 1000.0;
}

// ------------------------------------------------------------------------------------------------------------------
// zombies
void Sim::updateZombies() {
  const float dt = dt_;
  const u32 tick = tick_;
  const int N = hashN_;
  const float g0 = city_->g0, cell = city_->cell;
  const int flowSet = flowSet_;
  // while the hero zombie charges the line it shoulders the crowd aside (keeps him visible for the camera)
  const bool heroRun = heroPhase_ == 1 && heroZombie_ >= 0;
  const float heroX = heroRun ? ag_[(size_t)heroZombie_].x : 0.f;
  const float heroZ = heroRun ? ag_[(size_t)heroZombie_].z : 0.f;
  jobs().parallelFor(zSlots_, 48, [&](u32 b, u32 e, u32) {
    for (u32 k = b; k < e; k++) {
      const u32 i = zFirst_ + k;
      Agent& a = ag_[i];
      attackEv_[i] = -1;
      switch (a.state) {
        case AS_FREE:
        case AS_DEAD: break;
        case AS_STAGGER:
        case AS_MOVE:
        case AS_ATTACK:
        case AS_CRAWL: {
          if ((a.flags & AF_HERO) && a.state == AS_MOVE) break;  // scripted run
          a.t += dt;
          // choose a defender to go for
          bool recheck = ((tick + i) & 3u) == 0u;
          if (a.target >= 0) {
            u8 ts = ag_[(size_t)a.target].state;
            if (ts == AS_DYING || ts == AS_DEAD) a.target = -1;
          }
          if (recheck) a.target = nearestDefender(a.x, a.z, 20.f);
          float tx = 0.f, tz = 0.f, dist = 1e9f;
          if (a.target >= 0) {
            const Agent& d = ag_[(size_t)a.target];
            tx = d.x - a.x;
            tz = d.z - a.z;
            dist = fsqrt(tx * tx + tz * tz);
          }
          const bool runner = (a.flags & AF_RUNNER) != 0;
          if (a.state == AS_STAGGER) {
            a.vx *= std::max(0.f, 1.f - 6.f * dt);
            a.vz *= std::max(0.f, 1.f - 6.f * dt);
            float nx = a.x + a.vx * dt, nz = a.z + a.vz * dt;
            if (fineWalkable(nx, nz)) {
              a.x = nx;
              a.z = nz;
            }
            if (a.t > 0.42f) {
              a.state = AS_MOVE;
              a.gait = runner ? G_ZRUN : G_SHAMBLE;
              a.t = 0.f;
            }
            break;
          }
          if (a.state == AS_ATTACK) {
            if (a.target < 0 || dist > 1.7f) {
              a.state = AS_MOVE;
              a.gait = runner ? G_ZRUN : G_SHAMBLE;
            } else {
              float yawT = fatan2(tx, tz);
              a.yaw += stepToward(0.f, angleDiff(yawT, a.yaw), 8.f * dt);
              a.vx *= 0.7f;
              a.vz *= 0.7f;
              a.cool -= dt;
              if (a.cool <= 0.f) {
                attackEv_[i] = a.target;
                a.cool = 0.8f + 0.6f * rnd(a.seed, tick);
              }
              a.gait = G_ATTACK;
              break;
            }
          }
          if (a.state == AS_MOVE && a.target >= 0 && dist < 1.15f && absf(ag_[(size_t)a.target].y - a.y) < 1.2f) {
            a.state = AS_ATTACK;
            a.t = 0.f;
            a.gait = G_ATTACK;
            a.cool = 0.2f + 0.4f * rnd(a.seed, tick + 5u);
            break;
          }
          // desired direction: flow field, blended towards a nearby defender
          Vec2 f = sampleFlow(flowSet, a.x, a.z);
          float wx = f.x, wz = f.y;
          if (a.target >= 0) {
            float il = 1.f / std::max(dist, 0.01f);
            if (wx == 0.f && wz == 0.f) {
              wx = tx * il;
              wz = tz * il;
            } else if (dist < 6.f) {
              float w = 1.f - dist / 6.f;
              wx = wx * (1.f - w) + tx * il * w;
              wz = wz * (1.f - w) + tz * il * w;
              float l = fsqrt(wx * wx + wz * wz);
              if (l > 1e-4f) {
                wx /= l;
                wz /= l;
              }
            }
          }
          float spd = a.state == AS_CRAWL ? 0.45f : a.speed;
          // separation from the neighbours (snapshot of the previous tick)
          float sx = 0.f, sz = 0.f;
          {
            int cx = clampi((int)((a.x - g0) / cell), 0, N - 1), cz = clampi((int)((a.z - g0) / cell), 0, N - 1);
            int seen = 0;
            for (int j = std::max(0, cz - 1); j <= std::min(N - 1, cz + 1) && seen < 28; j++)
              for (int ii = std::max(0, cx - 1); ii <= std::min(N - 1, cx + 1); ii++) {
                size_t c = (size_t)j * (size_t)N + (size_t)ii;
                for (u32 q = hashStart_[c]; q < hashStart_[c + 1] && seen < 28; q++) {
                  seen++;
                  float dx = a.x - hashX_[q], dz = a.z - hashZ_[q];
                  float d2 = dx * dx + dz * dz;
                  if (d2 > 0.64f || d2 < 1e-6f) continue;
                  float d = fsqrt(d2);
                  float w = (0.8f - d) * (1.f / 0.8f);
                  sx += dx / d * w;
                  sz += dz / d * w;
                }
              }
          }
          if (heroRun) {
            float hdx = a.x - heroX, hdz = a.z - heroZ;
            if (hdz > -1.0f && hdz < 2.6f && absf(hdx) < 1.6f) {
              float side = absf(hdx) > 0.04f ? (hdx > 0.f ? 1.f : -1.f) : ((a.seed & 1u) ? 1.f : -1.f);
              sx += side * (1.f - absf(hdx) * (1.f / 1.6f)) * 3.2f;
            }
          }
          float kv = std::min(1.f, dt * 4.f);
          float ax = wx * spd + sx * 2.6f, az = wz * spd + sz * 2.6f;
          a.vx += (ax - a.vx) * kv;
          a.vz += (az - a.vz) * kv;
          float nx = a.x + a.vx * dt, nz = a.z + a.vz * dt;
          if (!fineWalkable(a.x, a.z)) {  // stuck inside a blocker: walk out freely
            a.x = nx;
            a.z = nz;
          } else if (fineWalkable(nx, nz)) {
            a.x = nx;
            a.z = nz;
          } else if (fineWalkable(nx, a.z)) {
            a.x = nx;
            a.vz *= 0.3f;
          } else if (fineWalkable(a.x, nz)) {
            a.z = nz;
            a.vx *= 0.3f;
          } else {
            a.vx *= 0.2f;
            a.vz *= 0.2f;
          }
          float cur = fsqrt(a.vx * a.vx + a.vz * a.vz);
          float yawT = (wx != 0.f || wz != 0.f) ? fatan2(wx, wz) : a.yaw;
          a.yaw += stepToward(0.f, angleDiff(yawT, a.yaw), 5.f * dt);
          float stride = runner ? 2.6f : 1.25f;
          a.phase = fractf(a.phase + dt * (0.22f + cur / stride));
          float tgtArms = (a.target >= 0 && dist < 14.f) ? 1.f : a.rest;
          a.armsUp += (tgtArms - a.armsUp) * std::min(1.f, dt * 2.f);
          float gy = groundHeight(a.x, a.z);
          a.groundY = gy;
          a.y += (gy - a.y) * std::min(1.f, dt * 14.f);
          if (a.state == AS_CRAWL) {
            a.gait = G_CRAWL;
            a.bodyPitch = 1.2f;
          } else if (a.gait != G_STAGGER) {
            a.gait = runner ? G_ZRUN : G_SHAMBLE;
          }
          break;
        }
        case AS_DYING: {
          a.t += dt;
          a.fall = std::min(1.f, a.t / 0.5f);
          float damp = std::max(0.f, 1.f - 3.5f * dt);
          a.vx *= damp;
          a.vz *= damp;
          float nx = a.x + a.vx * dt, nz = a.z + a.vz * dt;
          if (fineWalkable(nx, nz)) {
            a.x = nx;
            a.z = nz;
          }
          a.vy -= kGravity * dt;
          a.y += a.vy * dt;
          if (a.y <= a.groundY) {
            a.y = a.groundY;
            a.vy = 0.f;
          }
          float u = sstep(0.f, 0.55f, a.t);
          float target = a.spin < 0.f ? -1.45f : 1.45f;
          if (a.t < 0.05f) a.bodyPitch = std::fmod(a.bodyPitch, kTwoPi);
          a.bodyPitch = lerpf(a.bodyPitch, target, std::min(1.f, u * 0.5f + dt * 6.f));
          a.gait = G_DEAD;
          if (a.t >= 0.9f) {
            a.state = AS_DEAD;
            a.fall = 1.f;
            a.bodyPitch = target;
            a.pad = 0;
          }
          break;
        }
        case AS_LAUNCHED: {
          a.t += dt;
          a.vy -= kGravity * dt;
          a.x += a.vx * dt;
          a.z += a.vz * dt;
          a.y += a.vy * dt;
          a.bodyPitch += a.spin * dt;
          if (a.flags & AF_HERO) {  // the scripted leap: no tumbling
            a.bodyPitch = 0.62f + 0.12f * fsin(std::min(a.t, 1.2f) * 2.6f);
            if (a.y <= a.groundY && a.vy < 0.f) {
              a.y = a.groundY;
              a.state = AS_MOVE;
            }
            break;
          }
          if (a.y <= a.groundY && a.vy < 0.f) {
            a.y = a.groundY;
            if (a.vy < -4.f) {
              a.vy = -a.vy * 0.28f;
              a.vx *= 0.6f;
              a.vz *= 0.6f;
              a.spin *= 0.5f;
            } else {
              a.state = AS_DYING;
              a.t = 0.45f;
              a.vy = 0.f;
              a.spin = a.bodyPitch < 0.f ? -1.f : 1.f;
              a.bodyPitch = std::fmod(a.bodyPitch, kTwoPi);
              if (a.bodyPitch > kPi) a.bodyPitch -= kTwoPi;
              if (a.bodyPitch < -kPi) a.bodyPitch += kTwoPi;
            }
          }
          break;
        }
        default: break;
      }
    }
  });
}

// ------------------------------------------------------------------------------------------------------------------
// defenders
void Sim::agentAnim(const Agent& a, AnimParams* p) const {
  p->gait = a.gait;
  p->weapon = a.weapon;
  p->phase = a.phase;
  p->speed = a.speed;
  p->t = a.t;
  p->lean = a.lean;
  p->sway = a.sway;
  p->aimYaw = a.aimYaw;
  p->aimPitch = a.aimPitch;
  p->aimBlend = 1.f;
  p->recoil = a.recoil;
  p->armsUp = a.armsUp;
  p->fall = a.fall;
  p->seed = a.seed;
}

void Sim::updateDefenders() {
  const float dt = dt_;
  const u32 tick = tick_;
  jobs().parallelFor(nDef_, 4, [&](u32 b, u32 e, u32) {
    for (u32 i = b; i < e; i++) {
      Agent& a = ag_[i];
      ShotRec& sr = shotRec_[i];
      sr.count = 0;
      sr.target = -1;
      a.t += dt;
      a.flash = std::max(0.f, a.flash - dt);
      a.recoil = std::max(0.f, a.recoil - dt * 7.f);
      if (a.state == AS_DEAD) continue;
      if (a.state == AS_DYING) {
        a.fall = std::min(1.f, a.t / 0.6f);
        a.vx *= std::max(0.f, 1.f - 3.f * dt);
        a.vz *= std::max(0.f, 1.f - 3.f * dt);
        float nx = a.x + a.vx * dt, nz = a.z + a.vz * dt;
        if (fineWalkable(nx, nz) || (a.flags & AF_ELEVATED)) {
          a.x = nx;
          a.z = nz;
        }
        float target = a.spin < 0.f ? -1.45f : 1.45f;
        a.bodyPitch = lerpf(a.bodyPitch, target, std::min(1.f, sstep(0.f, 0.6f, a.t) * 0.5f + dt * 6.f));
        a.gait = G_DEAD;
        if (a.t >= 1.1f) {
          a.state = AS_DEAD;
          a.bodyPitch = target;
          a.fall = 1.f;
        }
        continue;
      }
      if (a.state == AS_STAGGER) {
        if (a.t > 0.45f) {
          a.state = AS_IDLE;
          a.t = 0.f;
        }
        a.gait = G_STAGGER;
        continue;
      }
      const WeaponDef& wd = weaponDef((WeaponType)a.weapon);
      const bool elevated = (a.flags & AF_ELEVATED) != 0;
      const bool hero = (int)i == heroSoldier_;
      const bool scripted = hero && (heroPhase_ == 1 || heroPhase_ == 2);
      float range = std::min(wd.range, elevated ? 110.f : 80.f);
      a.cool -= dt;
      if (a.cool < -0.1f) a.cool = -0.1f;
      // target
      if (scripted) {
        a.target = heroZombie_;
      } else {
        bool bad = a.target < 0 || !isAliveZ(ag_[(size_t)a.target].state);
        if (bad || ((tick + i) % 9u) == 0u) {
          float d = 0.f;
          float arc = elevated ? 3.2f : 1.5f;
          a.target = findTarget(a.x, a.z, a.yaw, range, arc, hashCombine(a.seed, tick / 9u), &d);
        }
      }
      if (a.target < 0) {
        a.state = AS_IDLE;
        a.gait = (a.flags & AF_KNEEL) ? G_KNEEL : G_IDLE;
        a.aimYaw = stepToward(a.aimYaw, 0.f, 3.f * dt);
        a.aimPitch = stepToward(a.aimPitch, 0.f, 2.f * dt);
        continue;
      }
      const Agent& t = ag_[(size_t)a.target];
      float dx = t.x - a.x, dz = t.z - a.z;
      float dist = fsqrt(dx * dx + dz * dz);
      float yawT = fatan2(dx, dz);
      float rel = angleDiff(yawT, a.yaw);
      if (absf(rel) > 1.0f) {  // turn the whole body
        a.yaw += stepToward(0.f, rel, std::max(0.f, absf(rel) - 0.7f) + 0.f) * std::min(1.f, 5.f * dt);
        rel = angleDiff(yawT, a.yaw);
      }
      a.aimYaw = stepToward(a.aimYaw, clampf(rel, -1.45f, 1.45f), 7.f * dt);
      float muzzleH = a.y + ((a.flags & AF_KNEEL) ? 0.95f : 1.4f) * a.scale;
      float pitchT = fatan2(t.y + 1.0f - muzzleH, std::max(dist, 1.f));
      a.aimPitch = stepToward(a.aimPitch, clampf(pitchT, -1.0f, 0.6f), 5.f * dt);
      a.state = AS_AIM;
      a.gait = (a.flags & AF_KNEEL) ? G_KNEEL : G_AIM;
      float err = absf(rel - a.aimYaw);
      if (a.rest > 0.f) {
        a.rest -= dt;
        continue;
      }
      if (scripted) continue;  // the hero soldier fires on cue
      if (err < 0.14f && dist < range) {
        int shots = 0;
        while (a.cool <= 0.f && a.burst > 0 && shots < 4) {
          shots++;
          a.burst--;
          a.cool += wd.fireInterval;
        }
        if (a.burst == 0) {
          float r = rnd(a.seed, tick);
          switch (a.weapon) {
            case W_LMG: a.rest = 0.5f + 0.9f * r; break;
            case W_SHOTGUN: a.rest = 0.6f + 1.4f * r; break;
            case W_HUNTING: a.rest = 0.9f + 2.2f * r; break;
            case W_PISTOL: a.rest = 1.2f + 2.5f * r; break;
            default: a.rest = 0.9f + 1.8f * r; break;
          }
          a.burst = (u8)std::max(1, (int)((float)wd.burst * (0.7f + 0.6f * rnd(a.seed, tick + 77u))));
        }
        if (shots > 0) {
          AnimParams p;
          agentAnim(a, &p);
          Vec3 m = muzzleOffsetModel(p);
          float s = fsin(a.yaw), c = fcos(a.yaw);
          sr.muzzle = Vec3(a.x + (m.x * c + m.z * s) * a.scale, a.y + m.y * a.scale, a.z + (-m.x * s + m.z * c) * a.scale);
          sr.target = a.target;
          sr.count = (u8)shots;
          a.recoil = 1.f;
          a.flash = 0.07f;
        }
      }
    }
  });
}

void Sim::collectShots() {
  for (u32 i = 0; i < nDef_; i++) {
    const ShotRec& sr = shotRec_[i];
    for (u32 k = 0; k < sr.count; k++) {
      ShotEvent e;
      e.muzzle = sr.muzzle;
      e.target = sr.target;
      e.weapon = ag_[i].weapon;
      e.team = ag_[i].team;
      e.shooter = i * 8u + k;
      shotQueue_.push_back(e);
    }
  }
}

// ------------------------------------------------------------------------------------------------------------------
// vehicle gunners (APC remote weapon stations, helicopter door gun)
void Sim::updateGunPosts() {
  const float dt = dt_;
  for (size_t gi = 0; gi < posts_.size(); gi++) {
    GunPost& g = posts_[gi];
    if (!g.active || g.vehicle < 0) continue;
    VehicleInst& v = veh_[(size_t)g.vehicle];
    const WeaponDef& wd = weaponDef((WeaponType)g.weapon);
    Mat34 vm = vehicleMatrix(v);
    Vec3 mount;
    if (g.kind == 0) {
      Mat34 bones[3];
      vehicleBones(v, bones, 3);
      mount = transformPoint(vm, transformPoint(bones[2], lib_->apc.gunPivot));
      g.muzzle = transformPoint(vm, transformPoint(bones[2], lib_->apc.muzzle));
    } else {
      mount = transformPoint(vm, Vec3(-1.35f, 1.7f, 1.0f));
      g.muzzle = mount;
    }
    g.cool -= dt;
    if (g.cool < -0.1f) g.cool = -0.1f;
    bool bad = g.target < 0 || !isAliveZ(ag_[(size_t)g.target].state);
    if (bad || ((tick_ + (u32)gi * 3u) % 12u) == 0u) {
      float d;
      float range = g.kind == 0 ? 95.f : 120.f;
      Vec3 ref = g.kind == 0 ? mount : Vec3(heli_.lightTarget.x, 0.f, heli_.lightTarget.z);
      g.target = findTarget(ref.x, ref.z, v.yaw, range * (g.kind == 0 ? 1.f : 0.4f), g.kind == 0 ? 1.7f : 3.2f, hashCombine(g.seed, tick_ / 12u), &d);
    }
    if (g.target < 0) {
      if (g.kind == 0) v.turret = stepToward(v.turret, 0.f, 1.2f * dt);
      continue;
    }
    const Agent& t = ag_[(size_t)g.target];
    Vec3 tp(t.x, t.y + 1.0f, t.z);
    Vec3 d = tp - mount;
    float dist = length(d);
    bool aligned = true;
    if (g.kind == 0) {
      float yawW = fatan2(d.x, d.z);
      float want = clampf(angleDiff(yawW, v.yaw), -2.6f, 2.6f);
      float cur = v.turret;
      v.turret = stepToward(cur, want, 2.4f * dt);
      float horiz = fsqrt(d.x * d.x + d.z * d.z);
      float elev = fatan2(d.y, std::max(horiz, 1.f));
      v.gun = stepToward(v.gun, clampf(elev, -0.3f, 0.9f), 1.5f * dt);
      aligned = absf(want - v.turret) < 0.1f;
    }
    if (g.rest > 0.f) {
      g.rest -= dt;
      continue;
    }
    if (aligned && dist < 135.f) {
      int shots = 0;
      while (g.cool <= 0.f && g.burst > 0 && shots < 4) {
        shots++;
        g.burst--;
        g.cool += wd.fireInterval * (g.kind == 0 ? 1.f : 1.15f);
      }
      if (g.burst <= 0) {
        g.rest = 0.7f + 1.5f * rnd(g.seed, tick_);
        g.burst = 8 + (int)(8.f * rnd(g.seed, tick_ + 3u));
      }
      for (int k = 0; k < shots; k++) {
        ShotEvent e;
        e.muzzle = g.muzzle;
        e.target = g.target;
        e.weapon = g.weapon;
        e.team = TEAM_JSDF;
        e.fromGun = 1;
        e.shooter = 100000u + (u32)gi * 16u + (u32)k;
        e.spreadMul = g.kind == 1 ? 1.8f : 1.f;
        shotQueue_.push_back(e);
        if (g.kind == 0) v.recoil = 1.f;
      }
    }
  }
}

// ------------------------------------------------------------------------------------------------------------------
// ordered resolution
void Sim::resolveBites() {
  for (u32 k = 0; k < zSlots_; k++) {
    i32 d = attackEv_[zFirst_ + k];
    if (d < 0) continue;
    stats_.totalBites++;
    damageDefender((u32)d, 9.f, zFirst_ + k);
  }
}

void Sim::damageDefender(u32 di, float dmg, u32 from) {
  Agent& d = ag_[di];
  if (d.state == AS_DYING || d.state == AS_DEAD) return;
  d.hp -= dmg;
  Vec3 p(d.x, d.y + 1.1f, d.z);
  const Agent& z = ag_[from];
  Vec3 dir = normalize(Vec3(d.x - z.x, 0.f, d.z - z.z));
  if (fxBudgetBlood_ > 0) {
    fxBlood(p, dir, 0.7f, hashCombine(from, tick_), false);
    fxBudgetBlood_--;
  }
  if (d.hp <= 0.f) {
    killAgent(di, dir, 2.2f);
    return;
  }
  if (d.state != AS_STAGGER && rnd(d.seed, tick_) < 0.35f) {
    d.state = AS_STAGGER;
    d.t = 0.f;
    d.gait = G_STAGGER;
  }
}

void Sim::killAgent(u32 i, Vec3 dir, float impulse) {
  Agent& a = ag_[i];
  if (a.state == AS_DYING || a.state == AS_DEAD) return;
  float fx = fsin(a.yaw), fz = fcos(a.yaw);
  bool fromFront = dir.x * fx + dir.z * fz < 0.f;
  a.state = AS_DYING;
  a.t = 0.f;
  a.fall = 0.f;
  a.vx = dir.x * impulse;
  a.vz = dir.z * impulse;
  a.spin = fromFront ? -1.f : 1.f;
  a.target = -1;
  a.gait = G_DEAD;
  a.bodyPitch = (a.flags & AF_KNEEL) ? 0.f : a.bodyPitch;
  a.flags &= (u8)~AF_BURN;
  if (a.team == TEAM_ZOMBIE) {
    stats_.totalKills++;
    stats_.killsThisTick++;
  }
}

void Sim::damageZombie(u32 zi, float dmg, Vec3 dir, bool head, Vec3 hitPos) {
  Agent& z = ag_[zi];
  if (!isAliveZ(z.state)) return;
  if (fxBudgetBlood_ > 0) {
    fxBlood(hitPos, dir, head ? 1.5f : 1.f, hashCombine(zi, tick_), true);
    fxBudgetBlood_--;
  }
  if (z.flags & AF_HERO) return;  // the hero zombie only dies on cue
  z.hp -= dmg;
  if (z.hp <= 0.f) {
    killAgent(zi, dir, head ? 3.4f : 2.4f);
    return;
  }
  float r = rnd(z.seed, tick_ + 31u);
  if (z.state == AS_CRAWL) return;
  if (r < 0.10f) {
    z.state = AS_CRAWL;
    z.gait = G_CRAWL;
    z.hp = std::min(z.hp, 1.2f);
    z.t = 0.f;
    z.vx = dir.x * 1.2f;
    z.vz = dir.z * 1.2f;
  } else {
    z.state = AS_STAGGER;
    z.gait = G_STAGGER;
    z.t = 0.f;
    z.vx = dir.x * 1.8f;
    z.vz = dir.z * 1.8f;
  }
}

void Sim::resolveShots() {
  u32 muzzleBudget = 36;
  for (const ShotEvent& e : shotQueue_) {
    stats_.shotsThisTick++;
    stats_.totalShots++;
    const WeaponDef& wd = weaponDef((WeaponType)e.weapon);
    const u32 h = hashCombine(e.shooter, tick_ * 2654435761u);
    Vec3 tp, dir;
    float dist = 30.f;
    bool alive = false;
    if (e.target >= 0) {
      const Agent& t = ag_[(size_t)e.target];
      alive = isAliveZ(t.state) || t.state == AS_LAUNCHED;
      tp = Vec3(t.x, t.y + 1.05f * t.scale, t.z);
      Vec3 d = tp - e.muzzle;
      dist = std::max(length(d), 0.5f);
      dir = d / dist;
    } else {
      dir = Vec3(0, 0, -1);
      tp = e.muzzle + dir * dist;
    }
    // accuracy falls off with distance and target speed
    bool hit = false, head = false;
    if (alive) {
      float speed = 0.f;
      const Agent& t = ag_[(size_t)e.target];
      speed = fsqrt(t.vx * t.vx + t.vz * t.vz);
      float p;
      if (e.weapon == W_SHOTGUN) p = clampf(1.0f - dist / 48.f, 0.08f, 0.95f);
      else p = clampf(0.80f - dist * 0.009f - speed * 0.05f, 0.12f, 0.8f);
      if (e.fromGun) p *= 0.75f;
      hit = e.forceHit != 0 || rnd(h, 1) < p;
      head = e.forceHit == 2 || (hit && rnd(h, 2) < (e.weapon == W_HUNTING ? 0.45f : 0.12f));
    }
    // weapon effects
    if (muzzleBudget > 0) {
      muzzleBudget--;
      fxMuzzle(e.muzzle, dir, e.weapon, h);
      addLight(e.muzzle + dir * 0.4f, Vec3(1.0f, 0.62f, 0.28f), 7.f + wd.muzzleFlash * 1.1f, 0.07f, wd.muzzleFlash * 0.9f);
      if (rnd(h, 8) < 0.5f) {
        Vec3 right = normalize(cross(Vec3(0, 1, 0), dir));
        fxCasing(e.muzzle - dir * 0.5f + Vec3(0, -0.1f, 0), right, h);
      }
    }
    // end point of the bullet
    Vec3 endp = tp;
    if (!hit) {
      float over = 8.f + 40.f * rnd(h, 4);
      Vec3 j(rnd(h, 5) - 0.5f, rnd(h, 6) - 0.5f, rnd(h, 7) - 0.5f);
      endp = tp + dir * over + j * (dist * 0.05f + 0.6f);
      if (endp.y < 0.f) {  // lands on the ground
        float tt = (e.muzzle.y) / std::max(e.muzzle.y - endp.y, 1e-3f);
        endp = e.muzzle + (endp - e.muzzle) * tt;
        endp.y = 0.f;
        if (fxBudgetMiss_ > 0) {
          fxBudgetMiss_--;
          fxImpact(endp, Vec3(0, 1, 0), h);
        }
      }
    }
    // tracer
    if (wd.tracerEvery > 0.f && rnd(h, 3) < wd.tracerEvery * 1.6f && tracers_.size() < 2048) {
      Tracer tr;
      tr.a = e.muzzle + dir * 0.6f;
      tr.b = endp;
      tr.age = 0.f;
      tr.speed = 520.f;
      tr.len = 9.f + 5.f * rnd(h, 9);
      tr.color = e.team == TEAM_JSDF ? packRGBA8(1.0f, 0.38f, 0.12f, 1.f) : packRGBA8(1.0f, 0.78f, 0.35f, 1.f);
      tr.width = e.weapon == W_LMG ? 0.07f : 0.05f;
      tracers_.push_back(tr);
    }
    if (hit) {
      float dmg = wd.damage * (head ? 3.6f : 1.f);
      if (e.weapon == W_SHOTGUN) dmg *= clampf(1.25f - dist / 40.f, 0.35f, 1.25f);
      damageZombie((u32)e.target, dmg, dir, head, tp);
    }
  }
}

// ------------------------------------------------------------------------------------------------------------------
// explosions
void Sim::queueExplosion(Vec3 p, float radius, float delay) {
  PendingExplosion pe;
  pe.p = p;
  pe.radius = radius;
  pe.delay = delay;
  pendingEx_.push_back(pe);
}

void Sim::explode(Vec3 p, float radius) {
  const int N = hashN_;
  const float g0 = city_->g0, cell = city_->cell;
  int cx = clampi((int)((p.x - g0) / cell), 0, N - 1), cz = clampi((int)((p.z - g0) / cell), 0, N - 1);
  int rr = (int)(radius / cell) + 1;
  u32 hits = 0;
  for (int j = std::max(0, cz - rr); j <= std::min(N - 1, cz + rr); j++)
    for (int ii = std::max(0, cx - rr); ii <= std::min(N - 1, cx + rr); ii++) {
      size_t c = (size_t)j * (size_t)N + (size_t)ii;
      for (u32 k = hashStart_[c]; k < hashStart_[c + 1]; k++) {
        Agent& a = ag_[hashList_[k]];
        if (!isAliveZ(a.state) || (a.flags & AF_HERO)) continue;
        float dx = a.x - p.x, dz = a.z - p.z;
        float d = fsqrt(dx * dx + dz * dz);
        if (d >= radius) continue;
        float f = 1.f - d / radius;
        float il = 1.f / std::max(d, 0.3f);
        u32 s = hashCombine(a.seed, tick_);
        hits++;
        stats_.totalKills++;
        stats_.killsThisTick++;
        if (f > 0.72f) {  // right in the fireball
          a.state = AS_DEAD;
          a.flags |= AF_GIBBED;
          a.pad = 0;
          continue;
        }
        a.state = AS_LAUNCHED;
        a.t = 0.f;
        a.fall = 1.f;
        a.gait = G_DEAD;
        a.vx = dx * il * (4.f + 11.f * f) + (rnd(s, 1) - 0.5f) * 2.f;
        a.vz = dz * il * (4.f + 11.f * f) + (rnd(s, 2) - 0.5f) * 2.f;
        a.vy = 4.5f + 9.f * f + 3.f * rnd(s, 3);
        a.spin = (rnd(s, 4) - 0.5f) * 2.f * (7.f + 8.f * f);
        a.bodyPitch = 0.f;
        a.target = -1;
      }
    }
  (void)hits;
  fxExplosion(p, radius, hashCombine(tick_, 0xE111u));
  addLight(p + Vec3(0, 3.f, 0), Vec3(1.0f, 0.62f, 0.3f), radius * 5.5f, 0.45f, 160.f);
  addShake(p, 1.f);
  flash_ = std::max(flash_, 0.30f);
  Emitter em;  // burning crater
  em.p = p + Vec3(0, 0.3f, 0);
  em.fireRate = 6.f;
  em.smokeRate = 9.f;
  em.size = 1.2f;
  em.seed = hashCombine(tick_, 0xFA11u);
  em.until = (float)time_ + 14.f;
  if (emitters_.size() < 48) emitters_.push_back(em);
}

void Sim::addShake(Vec3 p, float strength) {
  Shake s;
  s.p = p;
  s.strength = strength;
  s.age = 0.f;
  if (shakes_.size() < 16) shakes_.push_back(s);
}

float Sim::shakeAt(Vec3 p) const {
  float sum = 0.f;
  for (const Shake& s : shakes_) {
    float d = length(s.p - p);
    float att = 1.f / (1.f + d * d * 0.0016f);
    float env = std::exp(-s.age * 4.5f) * (1.f - sstep(0.5f, 0.9f, s.age));
    sum += s.strength * att * env;
  }
  return std::min(sum, 1.5f);
}

// ------------------------------------------------------------------------------------------------------------------
// scripted events, vehicles and hero choreography
void Sim::triggerBreach() {
  if (breached) return;
  breached = true;
  flowSet_ = 1;
  blockFineRect(-15.2f, kLineZ - 0.45f, -7.5f, kLineZ + 0.45f, 1);
  blockCoarseRect(-15.2f, kLineZ - 0.5f, -7.5f, kLineZ + 0.5f, 1);
  for (Barrier& b : barriers_)
    if (b.pos.z > kLineZ - 1.f && b.pos.z < kLineZ + 1.f && b.pos.x < -7.5f) b.breachRemoved = true;
  queueExplosion(Vec3(-11.f, 0.f, kLineZ - 1.f), 5.5f, 0.05f);
}

void Sim::aimTankAt(int tank, Vec3 p, float fireDelay) {
  TankPlan& tp = tankPlan_[tank & 1];
  tp.aim = p;
  tp.has = true;
  tp.fired = false;
  tp.fireIn = fireDelay;
}

Vec3 Sim::vehicleMuzzle(int vi) const {
  const VehicleInst& v = veh_[(size_t)vi];
  Mat34 bones[4];
  vehicleBones(v, bones, 4);
  Mat34 vm = vehicleMatrix(v);
  if (v.model == MODEL_TANK) return transformPoint(vm, transformPoint(bones[3], lib_->tank.muzzle));
  if (v.model == MODEL_APC) return transformPoint(vm, transformPoint(bones[2], lib_->apc.muzzle));
  return v.pos;
}

void Sim::startHeroRun() {
  Agent& z = ag_[(size_t)heroZombie_];
  z = Agent();
  z.team = TEAM_ZOMBIE;
  z.state = AS_MOVE;
  z.model = MODEL_Z_SALARYMAN;
  z.flags = AF_HERO | AF_RUNNER;
  z.gait = G_ZRUN;
  z.speed = 5.5f;
  z.hp = 1e9f;
  z.x = ag_[(size_t)heroSoldier_].x + 0.9f;
  z.z = -6.f;
  z.yaw = 0.f;
  z.seed = 0x5A1A12u;
  z.lean = 0.42f;
  z.armsUp = 0.9f;
  z.rest = 0.9f;
  z.sway = 0.05f;
  z.scale = 1.02f;
  z.tint = 0x80808080u;
  z.pad = 0;
  z.target = -1;
  heroPhase_ = 1;
  heroT_ = 0.f;
  heroLeapT_ = 0.f;
  for (TankPlan& tp : tankPlan_)  // cancel main gun volleys that have not been fired yet
    if (!tp.fired) tp.has = false;
}

void Sim::updateHero() {
  if (heroPhase_ == 0 || heroPhase_ == 4) return;
  const float dt = dt_;
  heroT_ += dt;
  Agent& z = ag_[(size_t)heroZombie_];
  Agent& s = ag_[(size_t)heroSoldier_];
  if (heroPhase_ == 1) {
    // run straight at the barricade in front of the hero rifleman
    Vec3 goal(s.x + 0.15f, 0.f, kLineZ - 5.2f);
    float dx = goal.x - z.x, dz = goal.z - z.z;
    float d = fsqrt(dx * dx + dz * dz);
    if (d < 0.45f) {
      heroPhase_ = 2;
      heroLeapT_ = 0.f;
      const float T = 1.02f;
      heroLeapFrom_ = Vec3(z.x, 0.f, z.z);
      heroLeapTo_ = Vec3(s.x + 0.05f, 0.f, s.z - 0.3f);
      z.state = AS_LAUNCHED;
      z.vx = (heroLeapTo_.x - z.x) / T;
      z.vz = (heroLeapTo_.z - z.z) / T;
      z.vy = 0.5f * kGravity * T;
      z.gait = G_ATTACK;
      z.t = 0.f;
      z.armsUp = 1.f;
    } else {
      float step = std::min(d, z.speed * dt);
      z.x += dx / d * step;
      z.z += dz / d * step;
      z.yaw += stepToward(0.f, angleDiff(fatan2(dx, dz), z.yaw), 8.f * dt);
      z.phase = fractf(z.phase + dt * z.speed / 2.4f);
      z.y = 0.f;
      z.t += dt;
    }
  } else if (heroPhase_ == 2) {
    heroLeapT_ += dt;
    z.yaw += stepToward(0.f, angleDiff(fatan2(s.x - z.x, s.z - z.z), z.yaw), 6.f * dt);
    if (heroLeapT_ >= 0.66f) {  // the rifleman fires: a forced head shot
      Vec3 tp(z.x, z.y + 1.5f, z.z);
      AnimParams p;
      agentAnim(s, &p);
      Vec3 m = muzzleOffsetModel(p);
      float sn = fsin(s.yaw), cs = fcos(s.yaw);
      Vec3 muz(s.x + (m.x * cs + m.z * sn) * s.scale, s.y + m.y * s.scale, s.z + (-m.x * sn + m.z * cs) * s.scale);
      ShotEvent e;
      e.muzzle = muz;
      e.target = heroZombie_;
      e.weapon = s.weapon;
      e.team = TEAM_JSDF;
      e.forceHit = 2;
      e.shooter = 900000u;
      shotQueue_.push_back(e);
      s.recoil = 1.f;
      s.flash = 0.09f;
      Vec3 dir = normalize(tp - muz);
      fxBlood(tp, dir, 2.2f, hashCombine(tick_, 0xB10Du), false);
      float vx = z.vx * 0.35f, vz = z.vz * 0.35f;
      killAgent((u32)heroZombie_, dir, 1.2f);
      z.vx += vx;
      z.vz += vz;
      z.vy = std::max(z.vy, 0.5f);
      z.spin = -1.f;
      z.flags &= (u8)~AF_HERO;  // from now on it is an ordinary corpse
      stats_.totalKills--;      // not counted twice (counted by killAgent)
      heroPhase_ = 3;
      heroT_ = 0.f;
    }
  } else if (heroPhase_ == 3) {
    if (heroT_ > 2.5f) heroPhase_ = 4;
  }
}

void Sim::scriptTick() {
  scriptTime_ += dt_;
  if (cfg_.heliAndEvents) {
    // periodic main gun volleys (the director may overrule them for particular shots)
    for (int i = 0; i < 2; i++) {
      TankPlan& tp = tankPlan_[i];
      if (!tp.has && !(heroPhase_ >= 1 && heroPhase_ <= 3)) {  // no volleys (blast smoke, flashes) while the hero sequence is filmed
        float due = 5.5f + 3.9f * (float)i + (float)nextVolley_ * 0.f;
        if (scriptTime_ > due && rnd(cfg_.seed, tick_ * 2u + (u32)i) < dt_ * 0.14f) {
          Vec3 tgt = nearestZombie(veh_[(size_t)tankIdx_[i]].pos, 38.f, 95.f, hashCombine(tick_, (u32)i + 41u));
          if (tgt.y > -500.f) {
            tp.aim = tgt;
            tp.has = true;
            tp.fired = false;
            tp.fireIn = 2.2f + 1.6f * rnd(tick_, (u32)i);
          }
        }
      }
    }
  }
  updateHero();
}

void Sim::updateVehicles() {
  const float dt = dt_;
  // tanks
  for (int i = 0; i < 2; i++) {
    if (tankIdx_[i] < 0) continue;
    VehicleInst& v = veh_[(size_t)tankIdx_[i]];
    TankPlan& tp = tankPlan_[i];
    v.recoil = std::max(0.f, v.recoil - dt * 1.4f);
    if (tp.has) {
      Vec3 d = tp.aim - v.pos;
      float want = clampf(angleDiff(fatan2(d.x, d.z), v.yaw), -3.0f, 3.0f);
      v.turret = stepToward(v.turret, want, 0.55f * dt);
      float horiz = fsqrt(d.x * d.x + d.z * d.z);
      float elev = fatan2(-1.74f, std::max(horiz, 5.f)) + 0.01f;
      v.gun = stepToward(v.gun, elev, 0.25f * dt);
      tp.fireIn -= dt;
      if (tp.fireIn <= 0.f && !tp.fired && absf(want - v.turret) < 0.05f) {
        tp.fired = true;
        Vec3 muz = vehicleMuzzle(tankIdx_[i]);
        Vec3 dir = normalize(tp.aim + Vec3(0, 1.f, 0) - muz);
        v.recoil = 0.6f;
        fxMuzzle(muz, dir, 255, hashCombine(tick_, (u32)i));
        addLight(muz + dir * 1.2f, Vec3(1.0f, 0.7f, 0.35f), 38.f, 0.3f, 120.f);
        addShake(muz, 0.55f);
        float dist = length(tp.aim - muz);
        queueExplosion(tp.aim, 6.5f, std::max(0.12f, dist / 700.f));
        tp.has = false;
      }
      if (tp.fireIn < -6.f) tp.has = false;
    }
  }
  // armoured carriers: recoil decay
  for (int i = 0; i < 2; i++)
    if (apcIdx_[i] >= 0) veh_[(size_t)apcIdx_[i]].recoil = std::max(0.f, veh_[(size_t)apcIdx_[i]].recoil - dt * 6.f);
  // helicopter orbit
  if (heliIdx_ >= 0) {
    VehicleInst& h = veh_[(size_t)heliIdx_];
    float t = (float)time_;
    // the helicopter patrols along the avenue (always above the street so that the street stays in view), nose on the target
    heli_.pos = Vec3(3.f + 7.f * fsin(0.087f * t + 1.9f), 68.f + 4.f * fsin(t * 0.7f), -22.f + 50.f * fsin(0.13f * t + 0.8f));
    heli_.lightTarget = Vec3(9.f * fsin(t * 0.31f), 0.f, -42.f + 20.f * fsin(t * 0.17f + 1.f));
    {
      // the search light picks out the hero zombie while it charges, leaps and dies
      static const bool noTrack = getenv("OB_NOTRACK") != nullptr;
      const bool track = !noTrack && heroPhase_ >= 1 && heroPhase_ <= 3 && heroZombie_ >= 0;
      heliHeroW_ = stepToward(heliHeroW_, track ? 1.f : 0.f, 0.8f * dt);
      if (heliHeroW_ > 0.f) {
        const Agent& hz = ag_[(size_t)heroZombie_];
        float w = heliHeroW_ * heliHeroW_ * (3.f - 2.f * heliHeroW_);
        heli_.lightTarget = lerp(heli_.lightTarget, Vec3(hz.x, 0.f, hz.z), w);
      }
    }
    heli_.yaw = fatan2(heli_.lightTarget.x - heli_.pos.x, heli_.lightTarget.z - heli_.pos.z);
    heli_.roll = 0.07f * fsin(t * 0.4f);
    heli_.pitch = 0.08f;
    h.pos = heli_.pos;
    h.yaw = heli_.yaw;
    h.pitch = heli_.pitch;
    h.roll = heli_.roll;
    h.rotor += dt * 28.f;
    h.tailRotor += dt * 120.f;
    h.castShadow = false;
    heli_.lightPos = transformPoint(vehicleMatrix(h), lib_->heli.lightPos);
  }
  // emitters (burning wrecks, craters)
  for (size_t i = 0; i < emitters_.size();) {
    Emitter& em = emitters_[i];
    if (time_ > em.until) {
      emitters_.erase(emitters_.begin() + (long)i);
      continue;
    }
    em.acc += em.fireRate * dt * cfg_.fxScale;
    em.acc2 += em.smokeRate * dt * cfg_.fxScale;
    while (em.acc >= 1.f) {
      em.acc -= 1.f;
      fxFire(em.p + Vec3((rnd(em.seed, tick_ + 1u) - 0.5f) * em.size, 0.f, (rnd(em.seed, tick_ + 2u) - 0.5f) * em.size * 2.f), em.size, hashCombine(em.seed, tick_));
    }
    while (em.acc2 >= 1.f) {
      em.acc2 -= 1.f;
      fxSmoke(em.p + Vec3(0, 0.6f, 0), em.size * 2.2f, 6.f + 3.f * rnd(em.seed, tick_ + 9u), 2.4f, hashCombine(em.seed, tick_ + 5u), 0.55f);
    }
    // flame flicker light
    if (((tick_ + (u32)i) & 3u) == 0u) addLight(em.p + Vec3(0, 1.2f, 0), Vec3(1.0f, 0.5f, 0.18f), 9.f + 4.f * em.size, 0.12f, 3.2f * em.size);
    i++;
  }
  // tracers
  for (size_t i = 0; i < tracers_.size();) {
    Tracer& t = tracers_[i];
    t.age += dt;
    float total = length(t.b - t.a);
    if (t.age * t.speed > total + t.len) tracers_[i] = tracers_.back(), tracers_.pop_back();
    else i++;
  }
}

u64 Sim::checksum() const {
  u64 h = 1469598103934665603ull;
  auto mix = [&](u32 v) {
    h ^= v;
    h *= 1099511628211ull;
  };
  for (const Agent& a : ag_) {
    if (a.state == AS_FREE) continue;
    u32 b[4];
    std::memcpy(&b[0], &a.x, 4);
    std::memcpy(&b[1], &a.z, 4);
    std::memcpy(&b[2], &a.hp, 4);
    b[3] = a.state;
    for (u32 v : b) mix(v);
  }
  mix((u32)stats_.totalKills);
  mix((u32)stats_.totalShots);
  return h;
}

}  // namespace ob
