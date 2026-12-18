// Outbreak Bench - particles, transient lights and effect spawners.
#include "assets/textures.h"
#include "sim/sim.h"

namespace ob {

namespace {
inline float rnd(u32 a, u32 b) { return hashf2(a, b); }
inline u32 col(float r, float g, float b, float a) { return packRGBA8(r, g, b, a); }
}  // namespace

void Sim::emit(const Particle& p) {
  if (parts_.empty()) return;
  parts_[partCursor_] = p;
  partCursor_ = (partCursor_ + 1u) % (u32)parts_.size();
}

void Sim::addLight(Vec3 p, Vec3 c, float radius, float life, float intensity) {
  if (lightFx_.size() >= 240) return;
  LightFx l;
  l.p = p;
  l.color = c;
  l.radius = radius;
  l.life = l.maxLife = life;
  l.intensity = intensity;
  lightFx_.push_back(l);
}

// ------------------------------------------------------------------------------------------------------------------
void Sim::updateParticles() {
  const float dt = dt_;
  const u32 n = (u32)parts_.size();
  jobs().parallelFor(n, 2048, [&](u32 b, u32 e, u32) {
    for (u32 i = b; i < e; i++) {
      Particle& p = parts_[i];
      if (p.life <= 0.f) continue;
      p.life -= dt;
      if (p.life <= 0.f) {
        p.life = 0.f;
        continue;
      }
      if (p.flags & 2) continue;  // flat decals do not move
      float dr = std::max(0.f, 1.f - p.drag * dt);
      p.v.x *= dr;
      p.v.y *= dr;
      p.v.z *= dr;
      p.v.y -= p.grav * dt;
      p.p.x += p.v.x * dt;
      p.p.y += p.v.y * dt;
      p.p.z += p.v.z * dt;
      p.rot += p.rotV * dt;
      if ((p.kind == PK_DEBRIS || p.kind == PK_CASING || p.kind == PK_EMBER || p.kind == PK_SPARK) && p.p.y < 0.03f) {
        p.p.y = 0.03f;
        if (p.v.y < -0.8f) {
          p.v.y = -p.v.y * 0.32f;
          p.v.x *= 0.55f;
          p.v.z *= 0.55f;
          p.rotV *= 0.5f;
        } else {
          p.v = Vec3(0, 0, 0);
          p.rotV = 0.f;
          p.grav = 0.f;
        }
      }
    }
  });
  // transient lights
  for (size_t i = 0; i < lightFx_.size();) {
    lightFx_[i].life -= dt;
    if (lightFx_[i].life <= 0.f) {
      lightFx_[i] = lightFx_.back();
      lightFx_.pop_back();
    } else {
      i++;
    }
  }
  stats_.lightsDynamic = (u32)lightFx_.size();
}

// ------------------------------------------------------------------------------------------------------------------
static Particle mk(PKind kind, u16 sprite, Vec3 p, Vec3 v, float life, float s0, float s1, u32 c0, u32 c1, float drag, float grav, u8 flags) {
  Particle q;
  q.kind = (u8)kind;
  q.sprite = sprite;
  q.p = p;
  q.v = v;
  q.life = q.maxLife = life;
  q.size0 = s0;
  q.size1 = s1;
  q.c0 = c0;
  q.c1 = c1;
  q.drag = drag;
  q.grav = grav;
  q.flags = flags;
  return q;
}

void Sim::fxMuzzle(Vec3 pos, Vec3 dir, u8 weapon, u32 seed) {
  const float fs = cfg_.fxScale;
  float size = 0.6f;
  switch (weapon) {
    case W_RIFLE: size = 0.34f; break;
    case W_LMG: size = 0.5f; break;
    case W_SHOTGUN: size = 0.62f; break;
    case W_HUNTING: size = 0.5f; break;
    case W_PISTOL: size = 0.22f; break;
    default: size = 4.5f; break;  // tank main gun
  }
  const bool big = weapon == 255;
  Particle f = mk(PK_MUZZLE, (u16)SPR_MUZZLE, pos + dir * (big ? 2.2f : 0.25f), dir * 2.f, big ? 0.14f : 0.055f, size, size * 1.35f, col(1.f, 0.85f, 0.55f, 1.f),
                  col(1.f, 0.5f, 0.2f, 0.f), 0.f, 0.f, 1);
  f.rot = rnd(seed, 1) * kTwoPi;
  emit(f);
  Particle g = mk(PK_GLOW, (u16)SPR_GLOW, pos + dir * 0.1f, Vec3(0, 0, 0), big ? 0.18f : 0.05f, size * 1.5f, size * 1.9f, col(1.f, 0.65f, 0.3f, 0.45f),
                  col(1.f, 0.4f, 0.1f, 0.f), 0.f, 0.f, 1);
  emit(g);
  int ns = big ? 24 : 2;
  for (int i = 0; i < ns; i++) {
    Vec3 j(rnd(seed, 10u + (u32)i) - 0.5f, rnd(seed, 30u + (u32)i) - 0.5f, rnd(seed, 50u + (u32)i) - 0.5f);
    float sp = big ? 18.f : 7.f;
    Particle s = mk(PK_SPARK, (u16)SPR_SPARK, pos + dir * 0.5f, (dir * (0.6f + rnd(seed, 70u + (u32)i)) + j * 0.7f) * sp, 0.12f + 0.15f * rnd(seed, 90u + (u32)i),
                    big ? 0.28f : 0.09f, 0.04f, col(1.f, 0.8f, 0.4f, 1.f), col(1.f, 0.3f, 0.05f, 0.f), 1.5f, 9.f, 1);
    emit(s);
  }
  if (big || rnd(seed, 3) < 0.35f * fs) {
    int nsm = big ? 7 : 1;
    for (int i = 0; i < nsm; i++) {
      Vec3 v = dir * (big ? 8.f : 1.6f) * (0.4f + rnd(seed, 110u + (u32)i)) + Vec3((rnd(seed, 120u + (u32)i) - 0.5f) * 1.5f, 0.5f + rnd(seed, 130u + (u32)i), (rnd(seed, 140u + (u32)i) - 0.5f) * 1.5f);
      Particle s = mk(PK_SMOKE, (u16)(rnd(seed, 4) < 0.5f ? SPR_PUFF : SPR_CLOUD), pos + dir * (big ? 3.f : 0.5f), v, (big ? 3.5f : 1.0f) + 0.6f * rnd(seed, 5), big ? 1.2f : 0.25f,
                      big ? 6.f : 1.3f, col(0.62f, 0.6f, 0.58f, big ? 0.55f : 0.30f), col(0.5f, 0.5f, 0.5f, 0.f), 1.6f, -0.15f, 0);
      s.rot = rnd(seed, 6) * kTwoPi;
      s.rotV = (rnd(seed, 7) - 0.5f) * 0.8f;
      emit(s);
    }
  }
}

void Sim::fxCasing(Vec3 pos, Vec3 right, u32 seed) {
  Vec3 v = right * (1.4f + 1.4f * rnd(seed, 21)) + Vec3((rnd(seed, 22) - 0.5f) * 0.8f, 1.6f + 1.2f * rnd(seed, 23), (rnd(seed, 24) - 0.5f) * 0.8f);
  Particle c = mk(PK_CASING, (u16)SPR_DEBRIS, pos, v, 1.5f, 0.045f, 0.045f, col(0.95f, 0.72f, 0.28f, 1.f), col(0.9f, 0.65f, 0.25f, 1.f), 0.f, 13.f, 0);
  c.rot = rnd(seed, 25) * kTwoPi;
  c.rotV = (rnd(seed, 26) - 0.5f) * 40.f;
  emit(c);
}

void Sim::fxBlood(Vec3 pos, Vec3 dir, float amount, u32 seed, bool decal) {
  const float fs = cfg_.fxScale;
  int n = std::max(1, (int)std::round(3.f * amount * fs));
  for (int i = 0; i < n; i++) {
    Vec3 j(rnd(seed, 1u + (u32)i) - 0.5f, rnd(seed, 11u + (u32)i) - 0.3f, rnd(seed, 21u + (u32)i) - 0.5f);
    Vec3 v = dir * (1.5f + 3.f * rnd(seed, 31u + (u32)i)) + j * 2.2f;
    Particle b = mk(PK_BLOOD, (u16)SPR_BLOOD, pos, v, 0.35f + 0.35f * rnd(seed, 41u + (u32)i), 0.14f * amount, 0.32f * amount, col(0.45f, 0.02f, 0.02f, 0.85f), col(0.3f, 0.01f, 0.01f, 0.f), 3.f, 7.f, 0);
    b.rot = rnd(seed, 51u + (u32)i) * kTwoPi;
    emit(b);
  }
  if (decal || amount > 1.f) {
    // pool of blood on the ground where the body falls
    float dd = 0.8f + 2.2f * rnd(seed, 61);
    Particle d = mk(PK_DECAL, (u16)SPR_BLOOD, Vec3(pos.x + dir.x * dd, 0.02f, pos.z + dir.z * dd), Vec3(0, 0, 0), 26.f + 14.f * rnd(seed, 62), 0.5f + 0.7f * rnd(seed, 63), 0.6f + 0.8f * rnd(seed, 63),
                    col(0.28f, 0.015f, 0.012f, 0.75f), col(0.2f, 0.012f, 0.01f, 0.f), 0.f, 0.f, 2);
    d.rot = rnd(seed, 64) * kTwoPi;
    emit(d);
  }
}

void Sim::fxImpact(Vec3 pos, Vec3 normal, u32 seed) {
  (void)normal;
  Particle d = mk(PK_DUST, (u16)SPR_PUFF, pos + Vec3(0, 0.1f, 0), Vec3((rnd(seed, 1) - 0.5f) * 0.8f, 1.2f + rnd(seed, 2), (rnd(seed, 3) - 0.5f) * 0.8f), 0.7f, 0.3f, 1.4f, col(0.6f, 0.55f, 0.47f, 0.5f),
                  col(0.5f, 0.46f, 0.4f, 0.f), 2.5f, 0.f, 0);
  d.rot = rnd(seed, 4) * kTwoPi;
  emit(d);
  for (int i = 0; i < 2; i++) {
    Particle s = mk(PK_SPARK, (u16)SPR_SPARK, pos + Vec3(0, 0.05f, 0), Vec3((rnd(seed, 5u + (u32)i) - 0.5f) * 5.f, 2.f + 3.f * rnd(seed, 7u + (u32)i), (rnd(seed, 9u + (u32)i) - 0.5f) * 5.f), 0.18f, 0.06f, 0.03f,
                    col(1.f, 0.85f, 0.5f, 1.f), col(1.f, 0.4f, 0.1f, 0.f), 1.f, 10.f, 1);
    emit(s);
  }
}

void Sim::fxSmoke(Vec3 pos, float size, float life, float rise, u32 seed, float alpha) {
  Vec3 v((rnd(seed, 1) - 0.5f) * 1.2f, rise * (0.7f + 0.6f * rnd(seed, 2)), (rnd(seed, 3) - 0.5f) * 1.2f);
  float g = 0.12f + 0.12f * rnd(seed, 4);
  Particle s = mk(PK_SMOKE, (u16)(rnd(seed, 5) < 0.5f ? SPR_SMOKE_DARK : SPR_CLOUD), pos, v, life, size * 0.5f, size * 1.8f, col(g * 1.5f, g * 1.45f, g * 1.4f, alpha), col(g, g, g, 0.f), 0.55f, -0.25f, 0);
  s.rot = rnd(seed, 6) * kTwoPi;
  s.rotV = (rnd(seed, 7) - 0.5f) * 0.4f;
  emit(s);
}

void Sim::fxFire(Vec3 pos, float size, u32 seed) {
  Vec3 v((rnd(seed, 1) - 0.5f) * 0.8f, 1.8f + 1.4f * rnd(seed, 2), (rnd(seed, 3) - 0.5f) * 0.8f);
  float sz = size * (0.8f + 0.8f * rnd(seed, 4));
  Particle f = mk(PK_FIRE, (u16)(rnd(seed, 5) < 0.5f ? SPR_FIRE : SPR_FIRE2), pos, v, 0.55f + 0.5f * rnd(seed, 6), sz, sz * 0.35f, col(1.f, 0.62f, 0.2f, 0.75f), col(1.f, 0.2f, 0.04f, 0.f), 0.9f, -1.2f, 1);
  f.rot = rnd(seed, 7) * kTwoPi;
  f.rotV = (rnd(seed, 8) - 0.5f) * 2.f;
  emit(f);
}

void Sim::fxExplosion(Vec3 pos, float radius, u32 seed) {
  const float fs = cfg_.fxScale;
  auto n = [&](int c) { return std::max(1, (int)std::round((float)c * fs)); };
  // core flash and glow
  emit(mk(PK_GLOW, (u16)SPR_GLOW, pos + Vec3(0, 2.f, 0), Vec3(0, 0, 0), 0.22f, radius * 2.2f, radius * 3.4f, col(1.f, 0.85f, 0.55f, 0.9f), col(1.f, 0.4f, 0.1f, 0.f), 0.f, 0.f, 1));
  // fireball
  for (int i = 0; i < n(18); i++) {
    u32 s = hashCombine(seed, 100u + (u32)i);
    Vec3 dirv = normalize(Vec3(rnd(s, 1) - 0.5f, 0.2f + rnd(s, 2) * 0.9f, rnd(s, 3) - 0.5f));
    Particle f = mk(PK_FIRE, (u16)(i & 1 ? SPR_FIRE : SPR_FIRE2), pos + dirv * radius * 0.25f + Vec3(0, 1.f, 0), dirv * (3.f + 7.f * rnd(s, 4)), 0.55f + 0.6f * rnd(s, 5), radius * (0.5f + 0.5f * rnd(s, 6)),
                    radius * (0.9f + 0.7f * rnd(s, 7)), col(1.f, 0.7f, 0.3f, 0.9f), col(1.f, 0.22f, 0.04f, 0.f), 2.2f, -2.5f, 1);
    f.rot = rnd(s, 8) * kTwoPi;
    f.rotV = (rnd(s, 9) - 0.5f) * 3.f;
    emit(f);
  }
  // smoke column
  for (int i = 0; i < n(16); i++) {
    u32 s = hashCombine(seed, 300u + (u32)i);
    Vec3 v((rnd(s, 1) - 0.5f) * 6.f, 3.f + 5.f * rnd(s, 2), (rnd(s, 3) - 0.5f) * 6.f);
    float g = 0.1f + 0.12f * rnd(s, 4);
    Particle sm = mk(PK_SMOKE, (u16)(i & 1 ? SPR_SMOKE_DARK : SPR_CLOUD), pos + Vec3((rnd(s, 5) - 0.5f) * radius, 1.5f, (rnd(s, 6) - 0.5f) * radius), v, 4.5f + 3.5f * rnd(s, 7), radius * 0.55f, radius * (1.7f + 0.8f * rnd(s, 8)),
                     col(g * 1.6f, g * 1.5f, g * 1.4f, 0.8f), col(g, g, g, 0.f), 0.9f, -0.3f, 0);
    sm.rot = rnd(s, 9) * kTwoPi;
    sm.rotV = (rnd(s, 10) - 0.5f) * 0.5f;
    emit(sm);
  }
  // dust ring along the ground
  for (int i = 0; i < n(22); i++) {
    u32 s = hashCombine(seed, 500u + (u32)i);
    float a = ((float)i + rnd(s, 1)) / (float)n(22) * kTwoPi;
    Vec3 v(fcos(a) * (11.f + 8.f * rnd(s, 2)), 0.6f + rnd(s, 3), fsin(a) * (11.f + 8.f * rnd(s, 2)));
    Particle d = mk(PK_DUST, (u16)SPR_PUFF, pos + Vec3(0, 0.4f, 0), v, 1.6f + 0.8f * rnd(s, 4), radius * 0.35f, radius * 1.1f, col(0.62f, 0.56f, 0.47f, 0.6f), col(0.5f, 0.46f, 0.4f, 0.f), 2.6f, 0.f, 0);
    d.rot = rnd(s, 5) * kTwoPi;
    emit(d);
  }
  // debris and sparks
  for (int i = 0; i < n(26); i++) {
    u32 s = hashCombine(seed, 700u + (u32)i);
    Vec3 v((rnd(s, 1) - 0.5f) * 18.f, 7.f + 12.f * rnd(s, 2), (rnd(s, 3) - 0.5f) * 18.f);
    Particle d = mk(PK_DEBRIS, (u16)SPR_DEBRIS, pos + Vec3(0, 0.8f, 0), v, 1.6f + 0.8f * rnd(s, 4), 0.14f + 0.25f * rnd(s, 5), 0.14f + 0.2f * rnd(s, 5), col(0.18f, 0.16f, 0.14f, 1.f), col(0.18f, 0.16f, 0.14f, 1.f), 0.05f, 14.f, 0);
    d.rot = rnd(s, 6) * kTwoPi;
    d.rotV = (rnd(s, 7) - 0.5f) * 14.f;
    emit(d);
  }
  for (int i = 0; i < n(40); i++) {
    u32 s = hashCombine(seed, 900u + (u32)i);
    Vec3 v = normalize(Vec3(rnd(s, 1) - 0.5f, rnd(s, 2) * 0.9f + 0.1f, rnd(s, 3) - 0.5f)) * (10.f + 18.f * rnd(s, 4));
    emit(mk(PK_SPARK, (u16)SPR_SPARK, pos + Vec3(0, 1.f, 0), v, 0.5f + 0.7f * rnd(s, 5), 0.18f, 0.05f, col(1.f, 0.8f, 0.4f, 1.f), col(1.f, 0.3f, 0.05f, 0.f), 0.6f, 11.f, 1));
  }
  // shock ring and scorch mark
  emit(mk(PK_RING, (u16)SPR_RING, pos + Vec3(0, 0.3f, 0), Vec3(0, 0, 0), 0.5f, radius * 0.6f, radius * 4.2f, col(1.f, 0.8f, 0.55f, 0.55f), col(1.f, 0.5f, 0.3f, 0.f), 0.f, 0.f, 1 | 2));
  emit(mk(PK_DECAL, (u16)SPR_SCORCH, pos + Vec3(0, 0.025f, 0), Vec3(0, 0, 0), 70.f, radius * 1.6f, radius * 1.7f, col(0.5f, 0.5f, 0.5f, 0.85f), col(0.5f, 0.5f, 0.5f, 0.f), 0.f, 0.f, 2));
}

}  // namespace ob
