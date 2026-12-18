// Outbreak Bench - render list construction: parallel culling, pose evaluation, particles, lights and light cones.
#include <algorithm>

#include "sim/sim.h"

namespace ob {

namespace {

inline u32 lerpColor(u32 a, u32 b, float t) {
  u32 out = 0;
  for (int s = 0; s < 32; s += 8) {
    float x = (float)((a >> s) & 255u), y = (float)((b >> s) & 255u);
    out |= (u32)clampf(x + (y - x) * t + 0.5f, 0.f, 255.f) << s;
  }
  return out;
}

Mat34 pivotRotation(Vec3 pivot, Quat q) {
  Mat34 m = mat34FromQTS(q, Vec3(0, 0, 0), 1.f);
  Vec3 rp = transformDir(m, pivot);
  m.r[0][3] = pivot.x - rp.x;
  m.r[1][3] = pivot.y - rp.y;
  m.r[2][3] = pivot.z - rp.z;
  return m;
}

InstanceGPU toGpu(const Mat34& m, u32 tint, u32 flags, u32 seed, u32 boneOffset) {
  InstanceGPU g;
  for (int j = 0; j < 4; j++) {
    g.r0[j] = m.r[0][j];
    g.r1[j] = m.r[1][j];
    g.r2[j] = m.r[2][j];
  }
  g.tint = tint;
  g.seedFlags = (seed & 0xffffu) | (flags << 16);
  g.boneOffset = boneOffset;
  g.aux = 0.f;
  return g;
}

InstanceGPU makeCone(Vec3 apex, Vec3 target, float halfAngle, float lengthScale, Vec3 color, float intensity) {
  Vec3 d = target - apex;
  float L = length(d) * lengthScale;
  Vec3 dir = normalize(d);
  Vec3 right = cross(dir, Vec3(0, 1, 0));
  if (lengthSq(right) < 1e-6f) right = Vec3(1, 0, 0);
  right = normalize(right);
  Vec3 up = cross(right, dir);
  float R = L * fsin(halfAngle) / fcos(halfAngle);
  Vec3 c0 = right * R, c1 = up * R, c2 = dir * L;
  InstanceGPU g;
  g.r0[0] = c0.x; g.r0[1] = c1.x; g.r0[2] = c2.x; g.r0[3] = apex.x;
  g.r1[0] = c0.y; g.r1[1] = c1.y; g.r1[2] = c2.y; g.r1[3] = apex.y;
  g.r2[0] = c0.z; g.r2[1] = c1.z; g.r2[2] = c2.z; g.r2[3] = apex.z;
  g.tint = packRGBA8(color, 1.f);
  g.seedFlags = 0;
  g.boneOffset = 0;
  g.aux = intensity;
  return g;
}

LightGPU makePoint(Vec3 p, float radius, Vec3 c) {
  LightGPU l;
  l.pos[0] = p.x; l.pos[1] = p.y; l.pos[2] = p.z; l.radius = radius;
  l.color[0] = c.x; l.color[1] = c.y; l.color[2] = c.z;
  l.spotInner = 2.f;
  l.dir[0] = 0.f; l.dir[1] = -1.f; l.dir[2] = 0.f;
  l.spotOuter = 0.f;
  return l;
}

LightGPU makeSpot(Vec3 p, Vec3 dir, float radius, Vec3 c, float innerDeg, float outerDeg) {
  LightGPU l = makePoint(p, radius, c);
  l.spotInner = fcos(innerDeg * kDeg2Rad);
  l.spotOuter = fcos(outerDeg * kDeg2Rad);
  l.dir[0] = dir.x; l.dir[1] = dir.y; l.dir[2] = dir.z;
  return l;
}

}  // namespace

// ------------------------------------------------------------------------------------------------------------------
Mat34 Sim::agentMatrix(const Agent& a) const {
  const float s = a.scale;
  Quat q = qY(a.yaw);
  Vec3 pos(a.x, a.y, a.z);
  if (a.state == AS_LAUNCHED && !(a.flags & AF_HERO)) {  // tumbling about the body centre
    Quat r = q * qX(a.bodyPitch);
    Vec3 c(0.f, 0.9f * s, 0.f);
    return mat34FromQTS(r, pos + c - qrotate(r, c), s);
  }
  if (a.bodyPitch != 0.f) {
    Quat r = q * qX(a.bodyPitch);
    float lift = 0.16f * absf(fsin(std::min(absf(a.bodyPitch), kHalfPi)));
    if (a.state == AS_CRAWL) lift = 0.22f;
    return mat34FromQTS(r, pos + Vec3(0, lift, 0), s);
  }
  return mat34FromQTS(q, pos, s);
}

Mat34 Sim::vehicleMatrix(const VehicleInst& v) const { return mat34FromQTS(qEuler(v.pitch, v.yaw, v.roll), v.pos, v.scale); }

void Sim::vehicleBones(const VehicleInst& v, Mat34* out, int count) const {
  for (int i = 0; i < count; i++) out[i].setIdentity();
  if (v.model == MODEL_TANK && count >= 4) {
    Mat34 m1 = pivotRotation(lib_->tank.turretPivot, qY(v.turret));
    Mat34 m2 = mul(m1, pivotRotation(lib_->tank.gunPivot, qX(-v.gun)));
    Mat34 rec;
    rec.r[2][3] = -v.recoil * 0.9f;
    out[1] = m1;
    out[2] = m2;
    out[3] = mul(m2, rec);
  } else if (v.model == MODEL_APC && count >= 3) {
    Mat34 m1 = pivotRotation(lib_->apc.turretPivot, qY(v.turret));
    Mat34 m2 = mul(m1, pivotRotation(lib_->apc.gunPivot, qX(-v.gun)));
    out[1] = m1;
    out[2] = m2;
  } else if (v.model == MODEL_HELI && count >= 3) {
    out[1] = pivotRotation(lib_->heli.turretPivot, qY(v.rotor));
    out[2] = pivotRotation(lib_->heli.gunPivot, qX(v.tailRotor));
  }
}

// ------------------------------------------------------------------------------------------------------------------
void Sim::buildRenderLists(const RenderParams& rp, RenderLists* out) {
  const double tb0 = nowSeconds();
  Mat4 view = mat4LookAt(rp.cam.pos, rp.cam.pos + rp.cam.forward, rp.cam.up);
  Mat4 proj = mat4PerspRevInf(rp.cam.fovY, rp.aspect, rp.cam.nearZ);
  Frustum fr = Frustum::fromViewProj(mul(proj, view));
  const Vec3 cam = rp.cam.pos;
  const float drawD2 = rp.drawDistance * rp.drawDistance;
  const float shadowD2 = rp.shadowDistance * rp.shadowDistance;

  // ---- characters: parallel two pass (visibility count, then pose + write) -------------------------------------------------
  const u32 nAg = (u32)ag_.size();
  const u32 CH = 64u;
  const u32 nCh = (nAg + CH - 1u) / CH;
  if (vis_.size() < nAg) vis_.resize(nAg);
  chunkOff_.assign((size_t)nCh + 1u, 0u);
  jobs().parallelFor(nCh, 1, [&](u32 b, u32 e, u32) {
    for (u32 c = b; c < e; c++) {
      u32 cnt = 0;
      u32 i1 = std::min(nAg, (c + 1u) * CH);
      for (u32 i = c * CH; i < i1; i++) {
        const Agent& a = ag_[i];
        u8 v = 0;
        if (a.state != AS_FREE && !(a.flags & AF_GIBBED)) {
          float dx = a.x - cam.x, dy = a.y - cam.y, dz = a.z - cam.z;
          if (dx * dx + dy * dy + dz * dz < drawD2) {
            if (fr.sphere(Vec3(a.x, a.y + 0.9f * a.scale, a.z), 1.45f * a.scale)) v = 1;
          }
        }
        vis_[i] = v;
        cnt += v;
      }
      chunkOff_[c + 1u] = cnt;
    }
  });
  for (u32 c = 0; c < nCh; c++) chunkOff_[c + 1u] += chunkOff_[c];
  const u32 reserve = 1400u;
  u32 totalAg = std::min(chunkOff_[nCh], rp.maxInstances > reserve ? rp.maxInstances - reserve : 0u);
  totalAg = std::min(totalAg, (rp.maxBones - 200u) / (u32)B_COUNT);
  out->inst.resize(totalAg);
  out->bones.resize(1u + (size_t)totalAg * B_COUNT);
  out->bones[0].setIdentity();
  const u32 wetFlag = rp.wet > 0.35f ? (u32)INST_WET : 0u;
  jobs().parallelFor(nCh, 1, [&](u32 b, u32 e, u32) {
    for (u32 c = b; c < e; c++) {
      u32 k = chunkOff_[c];
      u32 i1 = std::min(nAg, (c + 1u) * CH);
      for (u32 i = c * CH; i < i1; i++) {
        if (!vis_[i]) continue;
        if (k >= totalAg) break;
        const Agent& a = ag_[i];
        DrawInstance& di = out->inst[k];
        AnimParams p;
        agentAnim(a, &p);
        if (a.state == AS_LAUNCHED && (a.flags & AF_HERO)) {  // the pounce: straight body, arms reaching for the rifleman
          p.gait = G_ZRUN;
          p.lean = 0.05f;
          p.armsUp = 1.f;
        }
        evaluatePose(p, &out->bones[1u + (size_t)k * B_COUNT]);
        Mat34 m = agentMatrix(a);
        u32 flags = wetFlag;
        if (a.team == TEAM_ZOMBIE) flags |= INST_ZOMBIE;
        if (a.state == AS_DEAD) flags |= INST_CORPSE;
        if (a.flash > 0.f) flags |= INST_FLASH;
        di.gpu = toGpu(m, a.tint, flags, a.seed, 1u + k * (u32)B_COUNT);
        di.mesh = (u16)lib_->info[a.model].mesh;
        float dx = a.x - cam.x, dy = a.y - cam.y, dz = a.z - cam.z;
        di.castShadow = (dx * dx + dy * dy + dz * dz < shadowD2) ? 1 : 0;
        di.center = Vec3(a.x, a.y + 0.9f * a.scale, a.z);
        di.radius = 1.5f * a.scale;
        k++;
      }
    }
  });
  stats_.agentsVisible = totalAg;

  // ---- vehicles, props, barriers, parked cars (serial; a few hundred at most) ---------------------------------------------
  auto addModel = [&](u16 model, const Mat34& m, u32 tint, u32 flags, bool shadow, const Vec3* bonesIn, int nb, const VehicleInst* vi, float maxDist2) {
    (void)bonesIn;
    const ModelInfo& mi = lib_->info[model];
    Vec3 wc = transformPoint(m, mi.center);
    float rad = mi.radius * std::sqrt(m.r[0][0] * m.r[0][0] + m.r[1][0] * m.r[1][0] + m.r[2][0] * m.r[2][0]);
    Vec3 dd = wc - cam;
    if (lengthSq(dd) > maxDist2) return;
    if (!fr.sphere(wc, rad)) return;
    if (out->inst.size() >= rp.maxInstances) return;
    DrawInstance di;
    u32 boneOff = 0;
    if (nb > 1 && vi) {
      if (out->bones.size() + (size_t)nb > rp.maxBones) return;
      boneOff = (u32)out->bones.size();
      out->bones.resize(out->bones.size() + (size_t)nb);
      vehicleBones(*vi, &out->bones[boneOff], nb);
    }
    di.gpu = toGpu(m, tint, flags, hash32((u32)(wc.x * 13.f) ^ (u32)(wc.z * 7.f)), boneOff);
    di.mesh = (u16)mi.mesh;
    di.castShadow = shadow && lengthSq(dd) < shadowD2 * 1.6f;
    di.center = wc;
    di.radius = rad;
    out->inst.push_back(di);
  };
  for (size_t i = 0; i < veh_.size(); i++) {
    const VehicleInst& v = veh_[i];
    if (v.model == MODEL_HELI && !heli_.active) continue;
    addModel(v.model, vehicleMatrix(v), v.tint, v.flags | (rp.wet > 0.35f ? (u32)INST_WET : 0u) | ((v.model == MODEL_TANK || v.model == MODEL_APC || v.model == MODEL_TRUCK) ? 0u : 0u), v.castShadow, nullptr,
             (int)lib_->info[v.model].bones, &v, 300.f * 300.f);
  }
  for (const Barrier& b : barriers_) {
    if (b.breachRemoved) continue;
    addModel(b.model, mat34FromQTS(qY(b.yaw), b.pos, 1.f), 0x80808080u, 0u, true, nullptr, 1, nullptr, 220.f * 220.f);
  }
  for (size_t i = 0; i < city_->parked.size(); i++) {
    if (!parkedActive_[i]) continue;
    const ParkedVehicle& p = city_->parked[i];
    Mat34 m = mat34FromQTS(qEuler(p.pitch, p.yaw, p.roll), Vec3(p.x, 0.f, p.z), 1.f);
    u32 flags = p.flags | (rp.wet > 0.35f ? (u32)INST_WET : 0u);
    addModel(p.model, m, p.tint, flags, true, nullptr, 1, nullptr, 260.f * 260.f);
  }

  // ---- particles ----------------------------------------------------------------------------------------------------------
  const double tb1 = nowSeconds();
  {
    const u32 nP = (u32)parts_.size();
    const u32 PCH = 1024u;
    const u32 nPc = (nP + PCH - 1u) / PCH;
    pAlphaOff_.assign((size_t)nPc + 1u, 0u);
    pAddOff_.assign((size_t)nPc + 1u, 0u);
    const float pd2 = rp.drawDistance * rp.drawDistance * 0.7f;
    auto visible = [&](const Particle& p) {
      if (p.life <= 0.f) return false;
      Vec3 d = p.p - cam;
      if (lengthSq(d) > pd2) return false;
      float u = 1.f - p.life / p.maxLife;
      float sz = lerpf(p.size0, p.size1, u);
      return fr.sphere(p.p, sz * 1.5f);
    };
    jobs().parallelFor(nPc, 1, [&](u32 b, u32 e, u32) {
      for (u32 c = b; c < e; c++) {
        u32 ca = 0, cd = 0;
        u32 i1 = std::min(nP, (c + 1u) * PCH);
        for (u32 i = c * PCH; i < i1; i++) {
          const Particle& p = parts_[i];
          if (!visible(p)) continue;
          if (p.flags & 1) cd++;
          else ca++;
        }
        pAlphaOff_[c + 1u] = ca;
        pAddOff_[c + 1u] = cd;
      }
    });
    for (u32 c = 0; c < nPc; c++) {
      pAlphaOff_[c + 1u] += pAlphaOff_[c];
      pAddOff_[c + 1u] += pAddOff_[c];
    }
    u32 nA = std::min(pAlphaOff_[nPc], rp.maxParticles), nD = std::min(pAddOff_[nPc], rp.maxParticles);
    out->alpha.resize(nA);
    out->add.resize(nD);
    jobs().parallelFor(nPc, 1, [&](u32 b, u32 e, u32) {
      for (u32 c = b; c < e; c++) {
        u32 ka = pAlphaOff_[c], kd = pAddOff_[c];
        u32 i1 = std::min(nP, (c + 1u) * PCH);
        for (u32 i = c * PCH; i < i1; i++) {
          const Particle& p = parts_[i];
          if (!visible(p)) continue;
          float u = 1.f - p.life / p.maxLife;
          ParticleGPU g;
          g.x = p.p.x;
          g.y = p.p.y;
          g.z = p.p.z;
          g.size = lerpf(p.size0, p.size1, u);
          u32 colr = lerpColor(p.c0, p.c1, u);
          if (p.kind == PK_SMOKE || p.kind == PK_DUST) {  // soft fade in
            float fi = sstep(0.f, 0.12f, u);
            u32 a = (u32)((float)(colr >> 24) * fi);
            colr = (colr & 0x00ffffffu) | (a << 24);
          }
          g.color = colr;
          g.rot = p.rot;
          g.stretch = 0.f;
          g.frameFlags = (u32)p.sprite | ((p.flags & 2) ? (1u << 16) : 0u);
          if (p.flags & 1) {
            if (kd < nD) out->add[kd] = g;
            kd++;
          } else {
            if (ka < nA) out->alpha[ka] = g;
            ka++;
          }
        }
      }
    });
    stats_.particlesLive = pAlphaOff_[nPc] + pAddOff_[nPc];
  }

  // ---- tracers -------------------------------------------------------------------------------------------------------------
  out->lines.clear();
  for (const Tracer& t : tracers_) {
    Vec3 d = t.b - t.a;
    float total = length(d);
    if (total < 0.5f) continue;
    Vec3 dir = d / total;
    float head = std::min(total, t.age * t.speed);
    float tail = std::max(0.f, head - t.len);
    if (head - tail < 0.5f) continue;
    Vec3 mid = t.a + dir * (0.5f * (head + tail));
    if (!fr.sphere(mid, 0.5f * (head - tail))) continue;
    if (out->lines.size() >= rp.maxLines) break;
    LineGPU l;
    Vec3 a = t.a + dir * tail, b = t.a + dir * head;
    l.ax = a.x; l.ay = a.y; l.az = a.z; l.width = t.width;
    l.bx = b.x; l.by = b.y; l.bz = b.z;
    l.color = t.color;
    out->lines.push_back(l);
  }

  // ---- search lights (volumetric cones + spot lights) ------------------------------------------------------------------------
  out->cones.clear();
  out->lights.clear();
  const bool beams = rp.night > 0.2f;
  std::vector<LightGPU>& L = out->lights;
  if (beams) {
    const float beamI = saturate((rp.night - 0.15f) / 0.5f);
    if (heli_.active) {
      Vec3 apex = heli_.lightPos;
      Vec3 tgt = heli_.lightTarget;
      float dist = length(tgt - apex);
      if (out->cones.size() < rp.maxCones) out->cones.push_back(makeCone(apex, tgt, 0.075f, 1.12f, Vec3(1.0f, 0.95f, 0.82f), 0.45f * beamI * (1.f - 0.9f * heliHeroW_)));
      L.push_back(makeSpot(apex, normalize(tgt - apex), 150.f, Vec3(1.0f, 0.95f, 0.85f) * (1.5f * (dist * dist + 1.f) / 0.7f) * beamI, 3.0f, 7.5f));
    }
    for (int i = 0; i < 2; i++) {
      if (lightPropIdx_[i] < 0) continue;
      const VehicleInst& v = veh_[(size_t)lightPropIdx_[i]];
      float t = (float)time_;
      float sweep = 0.38f * fsin(t * (0.23f + 0.05f * (float)i) + 2.1f * (float)i);
      float yaw = v.yaw + sweep;
      Vec3 dir(fsin(yaw), 0.f, fcos(yaw));
      dir = normalize(dir + Vec3(0, 0.03f, 0));
      Vec3 apex = v.pos + Vec3(0, 1.38f, 0) + dir * 0.7f;
      Vec3 tgt = apex + dir * 95.f;
      if (out->cones.size() < rp.maxCones) out->cones.push_back(makeCone(apex, tgt, 0.045f, 1.f, Vec3(1.0f, 0.97f, 0.88f), 0.3f * beamI));
      L.push_back(makeSpot(apex + dir * 2.f, dir, 110.f, Vec3(1.0f, 0.97f, 0.88f) * (1.2f * 60.f * 60.f / 0.7f) * beamI, 2.2f, 5.5f));
    }
  }
  // police strobes
  {
    float ph = std::floor((float)time_ * 4.f);
    for (size_t i = 0; i < veh_.size(); i++) {
      const VehicleInst& v = veh_[i];
      if (v.model != MODEL_POLICE || !(v.flags & INST_STROBE)) continue;
      Vec3 p = v.pos + Vec3(0, 1.8f, 0);
      bool red = ((int)ph + (int)i) & 1;
      if (lengthSq(p - cam) < 120.f * 120.f) L.push_back(makePoint(p, 16.f, red ? Vec3(7.f, 0.25f, 0.2f) : Vec3(0.3f, 0.7f, 8.f)));
    }
  }
  // transient lights (muzzle flashes, explosions, fires)
  for (const LightFx& l : lightFx_) {
    float f = saturate(l.life / l.maxLife);
    if (lengthSq(l.p - cam) > (l.radius + 120.f) * (l.radius + 120.f)) continue;
    L.push_back(makePoint(l.p, l.radius, l.color * (l.intensity * (0.35f + 0.65f * f))));
  }
  // street lamps and neon, nearest first
  {
    const size_t budget = rp.maxLights > L.size() ? (size_t)rp.maxLights - L.size() : 0u;
    using Cand = LampCand;
    std::vector<Cand>& cand = lampCand_;
    cand.clear();
    const float lr2 = rp.lampRange * rp.lampRange;
    for (u32 i = 0; i < (u32)city_->lamps.size(); i++) {
      const LampSpot& s = city_->lamps[i];
      float d2 = lengthSq(s.pos - cam);
      if (d2 < lr2) cand.push_back({d2, i});
    }
    if (cand.size() > budget) {
      std::nth_element(cand.begin(), cand.begin() + (long)budget, cand.end(), [](const Cand& a, const Cand& b) { return a.d2 < b.d2; });
      cand.resize(budget);
    }
    const float nightK = saturate(rp.night * 1.4f);
    for (const Cand& c : cand) {
      const LampSpot& s = city_->lamps[c.i];
      float k = 1.f;
      if (s.kind == 0) k = nightK;
      else if (s.kind == 1) k = 0.15f + 0.85f * nightK;
      else k = 0.6f + 0.4f * nightK;
      if (k < 0.02f) continue;
      L.push_back(makePoint(s.pos, s.radius, s.color * k));
    }
  }
  if (L.size() > rp.maxLights) L.resize(rp.maxLights);
  const double tb2 = nowSeconds();
  stats_.msBuild = (tb2 - tb0) * 1000.0;
  (void)tb1;
}

}  // namespace ob
