// Outbreak Bench - simulation world: collision grids, flow fields, scenario layout, spawning and spatial hashes.
#include <queue>

#include "sim/sim.h"

namespace ob {

namespace {
constexpr float kInf = 1e30f;
constexpr float kLineZ = 25.0f;       // JSDF barricade (centre of a 2 m path cell)
constexpr float kEastX = 41.0f;       // vigilante barricades
constexpr float kFineCell = 0.5f;

inline float rnd(u32 a, u32 b) { return hashf2(a, b); }
}  // namespace

// ------------------------------------------------------------------------------------------------------------------
// grids
float Sim::groundHeight(float x, float z) const {
  for (size_t i = 0; i < roadX0_.size(); i++)
    if (x > roadX0_[i] && x < roadX1_[i]) return 0.f;
  for (size_t i = 0; i < roadZ0_.size(); i++)
    if (z > roadZ0_[i] && z < roadZ1_[i]) return 0.f;
  return 0.15f;
}

bool Sim::fineWalkable(float x, float z) const {
  int ix = (int)((x - city_->g0) * (1.f / fineCell_)), iz = (int)((z - city_->g0) * (1.f / fineCell_));
  if (ix < 0 || iz < 0 || ix >= fineN_ || iz >= fineN_) return false;
  return fine_[(size_t)iz * (size_t)fineN_ + (size_t)ix] != 0;
}

void Sim::blockFineRect(float x0, float z0, float x1, float z1, u8 value) {
  const float g0 = city_->g0;
  int ix0 = std::max(0, (int)std::floor((x0 - g0) / fineCell_)), ix1 = std::min(fineN_ - 1, (int)std::floor((x1 - g0) / fineCell_));
  int iz0 = std::max(0, (int)std::floor((z0 - g0) / fineCell_)), iz1 = std::min(fineN_ - 1, (int)std::floor((z1 - g0) / fineCell_));
  for (int iz = iz0; iz <= iz1; iz++)
    for (int ix = ix0; ix <= ix1; ix++) fine_[(size_t)iz * (size_t)fineN_ + (size_t)ix] = value;
}

void Sim::blockCoarseRect(float x0, float z0, float x1, float z1, u8 value) {
  const int gn = city_->gn;
  const float g0 = city_->g0, c = city_->cell;
  int ix0 = std::max(0, (int)std::floor((x0 - g0) / c)), ix1 = std::min(gn - 1, (int)std::floor((x1 - g0) / c));
  int iz0 = std::max(0, (int)std::floor((z0 - g0) / c)), iz1 = std::min(gn - 1, (int)std::floor((z1 - g0) / c));
  for (int iz = iz0; iz <= iz1; iz++)
    for (int ix = ix0; ix <= ix1; ix++) coarse_[(size_t)iz * (size_t)gn + (size_t)ix] = value;
}

void Sim::buildFlow(int set, const std::vector<Vec2>& seeds) {
  const int n = city_->gn;
  const float cell = city_->cell, g0 = city_->g0;
  std::vector<float>& dist = flowDist_[set];
  dist.assign((size_t)n * (size_t)n, kInf);
  using QE = std::pair<float, int>;
  std::priority_queue<QE, std::vector<QE>, std::greater<QE>> pq;
  for (const Vec2& s : seeds) {
    int ix = (int)((s.x - g0) / cell), iz = (int)((s.y - g0) / cell);
    if (ix < 0 || iz < 0 || ix >= n || iz >= n) continue;
    int c = iz * n + ix;
    if (!coarse_[(size_t)c]) continue;
    dist[(size_t)c] = 0.f;
    pq.push({0.f, c});
  }
  static const int ox[8] = {1, -1, 0, 0, 1, 1, -1, -1};
  static const int oz[8] = {0, 0, 1, -1, 1, -1, 1, -1};
  while (!pq.empty()) {
    QE e = pq.top();
    pq.pop();
    if (e.first > dist[(size_t)e.second]) continue;
    int ix = e.second % n, iz = e.second / n;
    for (int k = 0; k < 8; k++) {
      int nx = ix + ox[k], nz = iz + oz[k];
      if (nx < 0 || nz < 0 || nx >= n || nz >= n) continue;
      int nc = nz * n + nx;
      if (!coarse_[(size_t)nc]) continue;
      if (k >= 4 && (!coarse_[(size_t)(iz * n + nx)] || !coarse_[(size_t)(nz * n + ix)])) continue;  // no corner cutting
      float nd = e.first + cell * (k < 4 ? 1.f : 1.41421356f);
      if (nd < dist[(size_t)nc]) {
        dist[(size_t)nc] = nd;
        pq.push({nd, nc});
      }
    }
  }
  std::vector<Vec2>& dir = flowDir_[set];
  dir.assign((size_t)n * (size_t)n, Vec2(0.f, 0.f));
  for (int iz = 0; iz < n; iz++)
    for (int ix = 0; ix < n; ix++) {
      int c = iz * n + ix;
      float d0 = dist[(size_t)c];
      if (d0 >= kInf * 0.5f) continue;
      float sx = 0.f, sz = 0.f;
      for (int k = 0; k < 8; k++) {
        int nx = ix + ox[k], nz = iz + oz[k];
        if (nx < 0 || nz < 0 || nx >= n || nz >= n) continue;
        int nc = nz * n + nx;
        float dn = dist[(size_t)nc];
        if (dn >= kInf * 0.5f) continue;
        float w = d0 - dn;
        if (w <= 0.f) continue;
        float il = k < 4 ? 1.f : 0.70710678f;
        sx += (float)ox[k] * il * w;
        sz += (float)oz[k] * il * w;
      }
      float l = fsqrt(sx * sx + sz * sz);
      if (l > 1e-5f) dir[(size_t)c] = Vec2(sx / l, sz / l);
    }
}

Vec2 Sim::sampleFlow(int set, float x, float z) const {
  const int n = city_->gn;
  const float cell = city_->cell;
  float fx = (x - city_->g0) / cell - 0.5f, fz = (z - city_->g0) / cell - 0.5f;
  int ix = (int)std::floor(fx), iz = (int)std::floor(fz);
  float tx = fx - (float)ix, tz = fz - (float)iz;
  const std::vector<Vec2>& dir = flowDir_[set];
  float sx = 0.f, sz = 0.f;
  for (int j = 0; j < 2; j++)
    for (int i = 0; i < 2; i++) {
      int cx = clampi(ix + i, 0, n - 1), cz = clampi(iz + j, 0, n - 1);
      float w = (i ? tx : 1.f - tx) * (j ? tz : 1.f - tz);
      const Vec2& d = dir[(size_t)cz * (size_t)n + (size_t)cx];
      sx += d.x * w;
      sz += d.y * w;
    }
  float l = fsqrt(sx * sx + sz * sz);
  if (l < 1e-4f) return Vec2(0.f, 0.f);
  return Vec2(sx / l, sz / l);
}

bool Sim::flowDirAt(float x, float z, float* dx, float* dz) const {
  Vec2 d = sampleFlow(flowSet_, x, z);
  *dx = d.x;
  *dz = d.y;
  return d.x != 0.f || d.y != 0.f;
}

// ------------------------------------------------------------------------------------------------------------------
// spatial hashes
void Sim::rebuildHashes() {
  // Deterministic parallel counting sort of the living zombies into 2 m cells.  Blocks of slots and bands of cell rows have a
  // fixed size (independent of the number of threads), and within a cell zombies stay ordered by slot index, so the result
  // is bit identical to a serial build on every device.
  const int N = hashN_;
  const float g0 = city_->g0, cell = city_->cell;
  constexpr u32 kBlock = 512, kBands = 64;
  const u32 nSlots = zSlots_;
  const u32 nb = (nSlots + kBlock - 1u) / kBlock;
  const u32 rowsPerBand = ((u32)N + kBands - 1u) / kBands;
  const u32 nBands = ((u32)N + rowsPerBand - 1u) / rowsPerBand;
  hashCell_.resize(nSlots);
  hashBand_.resize(nSlots);
  hashCnt_.assign((size_t)nb * nBands, 0u);
  hashSeg_.resize((size_t)nb * nBands);
  hashBlockAlive_.assign(nb, 0u);
  hashBlockDead_.assign(nb, 0u);
  if (hashNewDead_.size() < nb) hashNewDead_.resize(nb);
  // pass A: classify every slot, count per (block, band)
  jobs().parallelFor(nb, 1, [&](u32 b0, u32 b1, u32) {
    for (u32 b = b0; b < b1; b++) {
      u32* cnt = &hashCnt_[(size_t)b * nBands];
      u32 alive = 0, dead = 0;
      std::vector<u32>& nd = hashNewDead_[b];
      nd.clear();
      const u32 s0 = b * kBlock, s1 = std::min(nSlots, s0 + kBlock);
      for (u32 k = s0; k < s1; k++) {
        Agent& a = ag_[zFirst_ + k];
        if (a.state == AS_MOVE || a.state == AS_ATTACK || a.state == AS_STAGGER || a.state == AS_CRAWL) {
          const int ix = clampi((int)((a.x - g0) / cell), 0, N - 1), iz = clampi((int)((a.z - g0) / cell), 0, N - 1);
          hashCell_[k] = (u32)(iz * N + ix);
          cnt[(u32)iz / rowsPerBand]++;
          alive++;
        } else {
          hashCell_[k] = 0xffffffffu;
          if (a.state == AS_DEAD) {
            dead++;
            if (a.pad == 0) {  // newly dead: enters the corpse queue (ordered by slot index)
              a.pad = 1;
              nd.push_back(zFirst_ + k);
            }
          }
        }
      }
      hashBlockAlive_[b] = alive;
      hashBlockDead_[b] = dead;
    }
  });
  u32 alive = 0, dead = 0;
  for (u32 b = 0; b < nb; b++) {
    alive += hashBlockAlive_[b];
    dead += hashBlockDead_[b];
    for (u32 i : hashNewDead_[b]) corpseQueue_.push_back(i);
  }
  aliveZ_ = alive;
  stats_.zombiesAlive = alive;
  stats_.zombiesDead = dead;
  hashBandBase_.assign((size_t)nBands + 1u, 0u);
  for (u32 band = 0; band < nBands; band++) {
    u32 run = hashBandBase_[band];
    for (u32 b = 0; b < nb; b++) {
      hashSeg_[(size_t)b * nBands + band] = run;
      run += hashCnt_[(size_t)b * nBands + band];
    }
    hashBandBase_[band + 1u] = run;
  }
  if (hashList_.size() < alive) {
    hashList_.resize(alive + 1024);
    hashX_.resize(alive + 1024);
    hashZ_.resize(alive + 1024);
  }
  // pass B: stable partition of the living slots by band
  jobs().parallelFor(nb, 1, [&](u32 b0, u32 b1, u32) {
    for (u32 b = b0; b < b1; b++) {
      u32 off[kBands];
      for (u32 band = 0; band < nBands; band++) off[band] = hashSeg_[(size_t)b * nBands + band];
      const u32 s0 = b * kBlock, s1 = std::min(nSlots, s0 + kBlock);
      for (u32 k = s0; k < s1; k++) {
        const u32 c = hashCell_[k];
        if (c == 0xffffffffu) continue;
        hashBand_[off[(c / (u32)N) / rowsPerBand]++] = k;
      }
    }
  });
  // pass C: every band sorts its own cells (counting sort, stable)
  jobs().parallelFor(nBands, 1, [&](u32 b0, u32 b1, u32) {
    thread_local std::vector<u32> cur;
    for (u32 band = b0; band < b1; band++) {
      const u32 c0 = band * rowsPerBand * (u32)N;
      const u32 c1 = std::min((u32)N * (u32)N, (band + 1u) * rowsPerBand * (u32)N);
      const u32 e0 = hashBandBase_[band], e1 = hashBandBase_[band + 1u];
      cur.assign((size_t)(c1 - c0), 0u);
      for (u32 e = e0; e < e1; e++) cur[hashCell_[hashBand_[e]] - c0]++;
      u32 run = e0;
      for (u32 c = c0; c < c1; c++) {
        const u32 n = cur[c - c0];
        hashStart_[c] = run;
        cur[c - c0] = run;
        run += n;
      }
      for (u32 e = e0; e < e1; e++) {
        const u32 k = hashBand_[e];
        const u32 p = cur[hashCell_[k] - c0]++;
        const Agent& a = ag_[zFirst_ + k];
        hashList_[p] = zFirst_ + k;
        hashX_[p] = a.x;
        hashZ_[p] = a.z;
      }
    }
  });
  hashStart_[(size_t)N * (size_t)N] = alive;
  // recycle the oldest corpses
  while (corpseQueue_.size() - corpseHead_ > cfg_.corpseMax) {
    u32 i = corpseQueue_[corpseHead_++];
    freeZombieSlot(i);
  }
  if (corpseHead_ > 4096) {
    corpseQueue_.erase(corpseQueue_.begin(), corpseQueue_.begin() + (long)corpseHead_);
    corpseHead_ = 0;
  }

  // defenders (8 m cells): only those a zombie can reach
  const int DN = defHashN_;
  const float dcell = 8.f;
  std::fill(defStart_.begin(), defStart_.end(), 0u);
  auto dcellOf = [&](const Agent& a) {
    int ix = clampi((int)((a.x - g0) / dcell), 0, DN - 1), iz = clampi((int)((a.z - g0) / dcell), 0, DN - 1);
    return iz * DN + ix;
  };
  u32 defAlive = 0;
  for (u32 i = 0; i < nDef_; i++) {
    const Agent& a = ag_[i];
    if (a.state == AS_DYING || a.state == AS_DEAD || (a.flags & AF_ELEVATED)) continue;
    defStart_[(size_t)dcellOf(a) + 1]++;
  }
  for (u32 i = 0; i < nDef_; i++) {
    const Agent& a = ag_[i];
    if (a.state != AS_DYING && a.state != AS_DEAD) defAlive++;
  }
  stats_.defendersAlive = defAlive;
  for (size_t c = 0; c < (size_t)DN * (size_t)DN; c++) defStart_[c + 1] += defStart_[c];
  std::copy(defStart_.begin(), defStart_.end() - 1, defCursor_.begin());
  for (u32 i = 0; i < nDef_; i++) {
    const Agent& a = ag_[i];
    if (a.state == AS_DYING || a.state == AS_DEAD || (a.flags & AF_ELEVATED)) continue;
    defList_[defCursor_[(size_t)dcellOf(a)]++] = i;
  }
}

int Sim::nearestDefender(float x, float z, float maxR) const {
  const int DN = defHashN_;
  const float g0 = city_->g0, dcell = 8.f;
  int cx = clampi((int)((x - g0) / dcell), 0, DN - 1), cz = clampi((int)((z - g0) / dcell), 0, DN - 1);
  int rr = (int)(maxR / dcell) + 1;
  float best = maxR * maxR;
  int bi = -1;
  for (int j = std::max(0, cz - rr); j <= std::min(DN - 1, cz + rr); j++)
    for (int i = std::max(0, cx - rr); i <= std::min(DN - 1, cx + rr); i++) {
      size_t c = (size_t)j * (size_t)DN + (size_t)i;
      for (u32 k = defStart_[c]; k < defStart_[c + 1]; k++) {
        const Agent& d = ag_[defList_[k]];
        float dx = d.x - x, dz = d.z - z;
        float d2 = dx * dx + dz * dz;
        if (d2 < best) {
          best = d2;
          bi = (int)defList_[k];
        }
      }
    }
  return bi;
}

int Sim::findTarget(float x, float z, float yaw, float maxR, float arc, u32 salt, float* outDist) const {
  const int N = hashN_;
  const float g0 = city_->g0, cell = city_->cell;
  int cx = clampi((int)((x - g0) / cell), 0, N - 1), cz = clampi((int)((z - g0) / cell), 0, N - 1);
  int maxRing = (int)(maxR / cell) + 1;
  float best = kInf, bestD = 0.f;
  int bi = -1;
  const float fx = fsin(yaw), fz = fcos(yaw);
  const bool useArc = arc < 3.0f;
  const float cosArc = fcos(arc);
  const float maxR2 = maxR * maxR;
  // the hero zombie of the scripted sequence is not shot at by anybody else (the rifleman takes the shot on cue)
  const u32 skip = (heroPhase_ == 1 || heroPhase_ == 2) && heroZombie_ >= 0 ? (u32)heroZombie_ : 0xffffffffu;
  auto visit = [&](int ix, int iz) {
    if (ix < 0 || iz < 0 || ix >= N || iz >= N) return;
    size_t c = (size_t)iz * (size_t)N + (size_t)ix;
    for (u32 k = hashStart_[c]; k < hashStart_[c + 1]; k++) {
      float dx = hashX_[k] - x, dz = hashZ_[k] - z;
      float d2 = dx * dx + dz * dz;
      if (d2 > maxR2 || d2 < 1.f || hashList_[k] == skip) continue;
      float d = fsqrt(d2);
      if (useArc && (dx * fx + dz * fz) < cosArc * d) continue;
      float score = d + 3.5f * rnd(salt, hashList_[k]);
      if (score < best) {
        best = score;
        bestD = d;
        bi = (int)hashList_[k];
      }
    }
  };
  for (int r = 0; r <= maxRing; r++) {
    if (bi >= 0 && (float)(r - 1) * cell > best) break;
    if (r == 0) {
      visit(cx, cz);
      continue;
    }
    for (int i = cx - r; i <= cx + r; i++) {
      visit(i, cz - r);
      visit(i, cz + r);
    }
    for (int j = cz - r + 1; j <= cz + r - 1; j++) {
      visit(cx - r, j);
      visit(cx + r, j);
    }
  }
  if (outDist) *outDist = bestD;
  return bi;
}

Vec3 Sim::nearestZombie(Vec3 from, float minDist, float maxDist, u32 salt) const {
  // pick a pseudo random living zombie whose distance lies in [minDist, maxDist]
  for (u32 k = 0; k < 48; k++) {
    u32 slot = zFirst_ + (hashCombine(salt, k) % zSlots_);
    const Agent& a = ag_[slot];
    if ((a.state != AS_MOVE && a.state != AS_ATTACK) || (a.flags & AF_HERO)) continue;
    float dx = a.x - from.x, dz = a.z - from.z;
    float d = fsqrt(dx * dx + dz * dz);
    if (d >= minDist && d <= maxDist) return Vec3(a.x, 0.f, a.z);
  }
  return Vec3(0.f, -1000.f, 0.f);
}

// ------------------------------------------------------------------------------------------------------------------
// agents
u32 Sim::allocZombieSlot() {
  if (freeList_.empty()) return 0xffffffffu;
  u32 i = freeList_.back();
  freeList_.pop_back();
  return i;
}

void Sim::freeZombieSlot(u32 i) {
  ag_[i] = Agent();
  ag_[i].state = AS_FREE;
  freeList_.push_back(i);
}

void Sim::spawnZombie(u32 slot, float x, float z, u32 seed, bool runner) {
  Agent& a = ag_[slot];
  a = Agent();
  a.team = TEAM_ZOMBIE;
  a.state = AS_MOVE;
  a.model = (u16)(MODEL_Z_SALARYMAN + (hash32(seed * 3u + 1u) % 8u));
  a.x = x;
  a.z = z;
  a.groundY = groundHeight(x, z);
  a.y = a.groundY;
  a.seed = seed;
  float r = rnd(seed, 11);
  if (runner || r > 0.86f) {
    a.flags |= AF_RUNNER;
    a.gait = G_ZRUN;
    a.speed = 3.0f + 2.0f * rnd(seed, 12);
    a.hp = 5.2f;
    a.lean = 0.25f + 0.2f * rnd(seed, 13);
  } else {
    a.gait = G_SHAMBLE;
    a.speed = (r < 0.62f ? 0.9f + 0.6f * rnd(seed, 12) : 1.6f + 0.8f * rnd(seed, 12));
    a.hp = 7.0f;
    a.lean = 0.12f + 0.3f * rnd(seed, 13);
  }
  a.sway = (rnd(seed, 14) - 0.5f) * 0.3f;
  a.armsUp = 0.1f + 0.6f * rnd(seed, 15);
  a.rest = a.armsUp;  // resting arm elevation
  a.scale = 0.95f + 0.12f * rnd(seed, 16);
  a.yaw = rnd(seed, 17) * kTwoPi;
  a.phase = rnd(seed, 18);
  a.target = -1;
  a.cool = 0.5f + rnd(seed, 19);
  {
    float v = 88.f + 40.f * rnd(seed, 20);
    auto ch = [&](u32 k) { return (u8)clampf(v + (rnd(seed, k) - 0.5f) * 26.f, 40.f, 160.f); };
    a.tint = (u32)ch(21) | ((u32)ch(22) << 8) | ((u32)ch(23) << 16) | 0x80000000u;
  }
}

bool Sim::spawnPoint(u32 gate, u32 salt, float* x, float* z) const {
  // outer gates feeding the three main corridors
  for (int tries = 0; tries < 8; tries++) {
    u32 s = hashCombine(salt, (u32)tries * 7919u + gate);
    float px, pz;
    switch (gate % 3u) {
      case 0: px = (rnd(s, 1) - 0.5f) * 24.f; pz = -150.f - 35.f * rnd(s, 2); break;
      case 1: px = 150.f + 35.f * rnd(s, 2); pz = (rnd(s, 1) - 0.5f) * 24.f; break;
      default: px = -150.f - 35.f * rnd(s, 2); pz = (rnd(s, 1) - 0.5f) * 24.f; break;
    }
    if (!fineWalkable(px, pz)) continue;
    *x = px;
    *z = pz;
    return true;
  }
  return false;
}

void Sim::spawnInitialCrowd() {
  const u32 want = (u32)(cfg_.zombieMax * 0.80f);
  u32 made = 0, guard = 0;
  while (made < want && guard < want * 40u) {
    guard++;
    u32 s = hashCombine(cfg_.seed * 1315423911u, guard);
    float r = rnd(s, 1), px = 0, pz = 0;
    float u = rnd(s, 2), v = rnd(s, 3);
    if (r < 0.55f) {  // north avenue
      px = (v - 0.5f) * 27.f;
      pz = -20.f - 215.f * std::pow(u, 1.5f);
    } else if (r < 0.67f) {  // east avenue
      px = kEastX + 4.f + 200.f * std::pow(u, 1.5f);
      pz = (v - 0.5f) * 27.f;
    } else if (r < 0.79f) {  // west avenue
      px = -kEastX - 4.f - 200.f * std::pow(u, 1.5f);
      pz = (v - 0.5f) * 27.f;
    } else if (r < 0.92f) {  // the crossing and its surroundings
      px = (u - 0.5f) * 44.f;
      pz = (v - 0.5f) * 40.f - 6.f;
    } else {  // everywhere else inside the district
      float a = u * kTwoPi, rad = 20.f + 190.f * v;
      px = rad * fcos(a);
      pz = rad * fsin(a);
    }
    if (!fineWalkable(px, pz)) continue;
    int ci = (int)((px - city_->g0) / city_->cell), cj = (int)((pz - city_->g0) / city_->cell);
    if (ci < 0 || cj < 0 || ci >= city_->gn || cj >= city_->gn) continue;
    if (flowDist_[0][(size_t)cj * (size_t)city_->gn + (size_t)ci] > kInf * 0.5f) continue;
    if (px > -15.f && px < 15.f && pz > 18.f) continue;  // keep the defenders' camp clean
    u32 slot = allocZombieSlot();
    if (slot == 0xffffffffu) break;
    spawnZombie(slot, px, pz, hashCombine(s, made), rnd(s, 5) < 0.12f);
    made++;
  }
}

void Sim::spawnStream(float dt) {
  if (aliveZ_ >= cfg_.zombieMax || cfg_.streamPerSecond <= 0.f) return;
  spawnAcc_ += cfg_.streamPerSecond * dt;
  while (spawnAcc_ >= 1.f) {
    spawnAcc_ -= 1.f;
    if (aliveZ_ >= cfg_.zombieMax) break;
    u32 slot = allocZombieSlot();
    if (slot == 0xffffffffu) break;
    float x, z;
    u32 salt = hashCombine(cfg_.seed + 77u, tick_ * 13u + (u32)slot);
    float gr = rnd(salt, 55);
    spawnGate_++;
    if (!spawnPoint(gr < 0.62f ? 0u : (gr < 0.81f ? 1u : 2u), salt, &x, &z)) {
      freeList_.push_back(slot);
      continue;
    }
    spawnZombie(slot, x, z, salt, rnd(salt, 99) < 0.5f);  // the late waves are faster
    aliveZ_++;
  }
}

u32 Sim::addDefender(u16 model, float x, float z, float yaw, float y, u8 flags, u32 seed) {
  Agent a;
  a.team = isJsdfModel(model) ? TEAM_JSDF : TEAM_VIG;
  a.model = model;
  a.weapon = (u8)lib_->info[model].weapon;
  a.x = x;
  a.z = z;
  a.y = y;
  a.groundY = y;
  a.yaw = yaw;
  a.flags = flags;
  a.state = AS_IDLE;
  a.gait = G_IDLE;
  a.seed = seed;
  a.hp = 100.f;
  a.scale = 0.97f + 0.08f * rnd(seed, 1);
  a.phase = rnd(seed, 2);
  const WeaponDef& wd = weaponDef((WeaponType)a.weapon);
  a.burst = (u8)std::max(1, (int)((float)wd.burst * (0.7f + 0.6f * rnd(seed, 3))));
  a.cool = rnd(seed, 4) * 1.2f;
  a.rest = rnd(seed, 5) * 0.8f;
  a.sway = (rnd(seed, 6) - 0.5f) * 0.1f;
  if (flags & AF_KNEEL) a.gait = G_KNEEL;
  auto ch = [&](u32 k) { return (u8)(128.f + (rnd(seed, k) - 0.5f) * 36.f); };
  a.tint = (u32)ch(7) | ((u32)ch(8) << 8) | ((u32)ch(9) << 16) | 0x80000000u;
  ag_.push_back(a);
  return (u32)ag_.size() - 1u;
}

int Sim::veh(u16 model, Vec3 pos, float yaw, u32 tint, u32 flags) {
  VehicleInst v;
  v.model = model;
  v.pos = pos;
  v.yaw = yaw;
  v.tint = tint;
  v.flags = flags;
  veh_.push_back(v);
  return (int)veh_.size() - 1;
}

void Sim::placeBarrierLine(float x0, float z0, float x1, float z1, u16 model, float yaw, float spacing) {
  float len = length(Vec3(x1 - x0, 0, z1 - z0));
  int n = std::max(1, (int)std::round(len / spacing));
  for (int i = 0; i < n; i++) {
    float t = ((float)i + 0.5f) / (float)n;
    Barrier b;
    b.pos = Vec3(lerpf(x0, x1, t), 0.f, lerpf(z0, z1, t));
    b.yaw = yaw;
    b.model = model;
    b.breachRemoved = false;
    barriers_.push_back(b);
  }
}

// ------------------------------------------------------------------------------------------------------------------
void Sim::buildScenario() {
  const float PI = kPi;
  Rng rng(cfg_.seed * 7919u + 3u, 11);
  std::vector<Vec2> seeds0, seeds1;

  // ---- JSDF checkpoint across the main avenue (south of the crossing), facing north ---------------------------------
  placeBarrierLine(-13.5f, kLineZ, 13.5f, kLineZ, MODEL_JERSEY, kHalfPi, 3.0f);
  blockFineRect(-15.2f, kLineZ - 0.45f, 15.2f, kLineZ + 0.45f, 0);
  blockCoarseRect(-15.2f, kLineZ - 0.5f, 15.2f, kLineZ + 0.5f, 0);
  for (float x = -14.f; x <= 14.f; x += 2.f) seeds0.push_back(Vec2(x, kLineZ - 2.0f));

  // tanks and armoured personnel carriers behind the barrier
  tankIdx_[0] = veh(MODEL_TANK, Vec3(-5.6f, 0.f, kLineZ + 5.3f), PI, 0x80808080u);
  tankIdx_[1] = veh(MODEL_TANK, Vec3(5.6f, 0.f, kLineZ + 5.3f), PI, 0x80808080u);
  apcIdx_[0] = veh(MODEL_APC, Vec3(-11.2f, 0.f, kLineZ + 6.5f), PI + 0.12f);
  apcIdx_[1] = veh(MODEL_APC, Vec3(11.2f, 0.f, kLineZ + 6.5f), PI - 0.12f);
  veh(MODEL_TRUCK, Vec3(-9.5f, 0.f, kLineZ + 17.f), PI * 0.5f + 0.05f);
  veh(MODEL_TRUCK, Vec3(9.8f, 0.f, kLineZ + 22.f), -PI * 0.5f);
  veh(MODEL_TENT, Vec3(-10.8f, 0.f, kLineZ + 26.f), 0.f);
  veh(MODEL_TENT, Vec3(10.8f, 0.f, kLineZ + 30.f), 0.f);
  veh(MODEL_GENERATOR, Vec3(-3.f, 0.f, kLineZ + 14.f), 0.4f);
  veh(MODEL_GENERATOR, Vec3(3.4f, 0.f, kLineZ + 12.5f), -0.3f);
  for (int i = 0; i < 6; i++) veh(MODEL_CRATE, Vec3(-2.5f + 0.9f * (float)(i % 3), 0.5f * (float)(i / 3), kLineZ + 9.f), 0.1f * (float)i);
  for (int i = 0; i < 4; i++) veh(MODEL_DRUM, Vec3(7.5f + 0.7f * (float)i, 0.f, kLineZ + 9.5f + 0.4f * (float)(i & 1)), 0.f);
  lightPropIdx_[0] = veh(MODEL_SEARCHLIGHT, Vec3(-8.0f, 0.f, kLineZ + 3.0f), PI);
  lightPropIdx_[1] = veh(MODEL_SEARCHLIGHT, Vec3(8.0f, 0.f, kLineZ + 3.0f), PI);
  for (int i = 0; i < 5; i++) veh(MODEL_SANDBAGS, Vec3(-12.8f + 6.4f * (float)i, 0.f, kLineZ + 1.05f), kHalfPi * 0.f + 0.f);
  for (int i = 0; i < 6; i++) veh(MODEL_CONE, Vec3(-12.f + 4.8f * (float)i, 0.f, kLineZ - 3.2f + 0.3f * (float)(i & 1)), 0.f);

  // ---- vigilante barricades on the east and west arm of the main E-W avenue ---------------------------------------
  for (int side = -1; side <= 1; side += 2) {
    const float sx = (float)side;
    const float bx = sx * kEastX;
    const struct {
      u16 model;
      float z;
    } line[] = {{MODEL_BUS, -10.8f}, {MODEL_POLICE, -3.1f}, {MODEL_VAN, 1.9f}, {MODEL_POLICE, 6.9f}, {MODEL_VAN, 11.7f}};
    for (const auto& l : line) veh(l.model, Vec3(bx + rng.range(-0.25f, 0.25f), 0.f, l.z), rng.range(-0.1f, 0.1f) + (rng.chance(0.5f) ? 0.f : PI),
                                   l.model == MODEL_POLICE ? 0x80808080u : packRGBA8(0.8f, 0.8f, 0.8f, 0.5f), l.model == MODEL_POLICE ? (u32)(INST_STROBE | INST_LIGHTS_ON) : 0u);
    placeBarrierLine(bx, 14.0f, bx, 16.0f, MODEL_JERSEY, 0.f, 3.0f);
    placeBarrierLine(bx, -16.5f, bx, -15.5f, MODEL_JERSEY, 0.f, 3.0f);
    blockFineRect(bx - 1.7f, -16.4f, bx + 1.7f, 16.4f, 0);
    blockCoarseRect(bx - 1.7f, -16.4f, bx + 1.7f, 16.4f, 0);
    for (float z = -13.f; z <= 13.f; z += 2.f) seeds0.push_back(Vec2(bx + sx * 3.5f, z));
    // sand bags and cones in front of the cars
    veh(MODEL_SANDBAGS, Vec3(bx - sx * 3.0f, 0.f, -2.f), kHalfPi);
    veh(MODEL_SANDBAGS, Vec3(bx - sx * 3.0f, 0.f, 5.5f), kHalfPi);
    veh(MODEL_CRATE, Vec3(bx - sx * 6.f, 0.f, -4.f), 0.3f);
    veh(MODEL_CRATE, Vec3(bx - sx * 6.5f, 0.f, 3.5f), -0.2f);
    veh(MODEL_DRUM, Vec3(bx - sx * 8.f, 0.f, 8.f), 0.f);
  }

  // ---- defenders ------------------------------------------------------------------------------------------------------
  // JSDF line
  u32 nJ = std::max(4u, cfg_.jsdf);
  {
    std::vector<Vec3> slots;  // x, z, kneel
    for (float x = -12.6f; x <= 12.7f; x += 1.55f) slots.push_back(Vec3(x, kLineZ + 1.6f, 1.f));
    for (float x = -11.8f; x <= 11.9f; x += 2.3f) slots.push_back(Vec3(x + 0.4f, kLineZ + 3.6f, 0.f));
    for (float x = -9.f; x <= 9.f; x += 3.0f) slots.push_back(Vec3(x, kLineZ + 9.6f + 0.8f * rng.f(), 0.f));
    u32 count = 0;
    size_t step = std::max<size_t>(1, slots.size() / nJ);
    for (size_t si = 0; si < slots.size() && count < nJ; si += step) {
      float x = slots[si].x + rng.range(-0.15f, 0.15f), z = slots[si].y;
      if (z < kLineZ + 6.5f && std::abs(x - 2.6f) < 2.7f) continue;  // keep a lane free around the hero rifleman (camera work)
      u32 seed = hashCombine(cfg_.seed, 500u + count);
      float r = rnd(seed, 41);
      u16 model = r < 0.64f ? MODEL_JSDF_RIFLE : (r < 0.86f ? MODEL_JSDF_LMG : MODEL_JSDF_OFFICER);
      u8 flags = 0;
      bool front = z < kLineZ + 2.5f;
      if (front && slots[si].z > 0.5f && rnd(seed, 42) < 0.55f) flags |= AF_KNEEL;
      if (model == MODEL_JSDF_OFFICER) flags &= (u8)~AF_KNEEL;
      u32 id = addDefender(model, x, z, PI + rng.range(-0.12f, 0.12f), 0.f, flags, seed);
      (void)id;
      count++;
    }
    // the camera's hero rifleman: kneeling at the barrier, slightly right of the avenue's centre
    heroSoldier_ = (int)addDefender(MODEL_JSDF_RIFLE, 2.6f, kLineZ + 1.25f, PI, 0.f, AF_KNEEL | AF_HERO, hashCombine(cfg_.seed, 9001u));
    ag_[(size_t)heroSoldier_].hp = 1e9f;
    ag_[(size_t)heroSoldier_].scale = 1.0f;
    ag_[(size_t)heroSoldier_].tint = 0x80808080u;
  }
  // vigilante groups at both barricades (behind the vehicles, facing outwards)
  u32 nV = std::max(8u, cfg_.vigilantes);
  u32 nRoof = std::min<u32>(nV / 5u, (u32)city_->rooftops.size() * 2u), nBridge = std::min<u32>(nV / 7u, 8u);
  u32 nGround = nV - nRoof - nBridge;
  u32 perSide = std::max(2u, nGround / 2u);
  for (int side = -1; side <= 1; side += 2) {
    const float sx = (float)side;
    for (u32 k = 0; k < perSide; k++) {
      u32 seed = hashCombine(cfg_.seed, 3000u + k + (side > 0 ? 100u : 0u));
      float row = (float)(k % 3u);
      float x = sx * (kEastX - 3.2f - row * 1.7f - 0.4f * rnd(seed, 1));
      float z = -12.5f + 25.f * ((float)(k / 3u) + 0.5f) / (float)((perSide + 2u) / 3u) + rng.range(-0.5f, 0.5f);
      float r = rnd(seed, 2);
      u16 model = r < 0.4f ? MODEL_VIG_SHOTGUN : (r < 0.8f ? MODEL_VIG_RIFLE : MODEL_VIG_LEADER);
      u8 flags = (row < 0.5f && rnd(seed, 3) < 0.4f) ? AF_KNEEL : 0;
      addDefender(model, x, z, sx * kHalfPi + rng.range(-0.15f, 0.15f), 0.f, flags, seed);
    }
  }
  // pedestrian bridge over the avenue (shooting down onto the street)
  for (u32 k = 0; k < nBridge; k++) {
    u32 seed = hashCombine(cfg_.seed, 5000u + k);
    float x = -9.f + 18.f * ((float)k + 0.5f) / (float)nBridge;
    u16 model = (k % 3u == 0) ? MODEL_VIG_LEADER : (k % 3u == 1 ? MODEL_VIG_RIFLE : MODEL_VIG_SHOTGUN);
    addDefender(model, x, city_->bridgeZ + 0.9f, PI, city_->bridgeY + 0.25f, AF_STATIC | AF_ELEVATED, seed);
  }
  // rooftop marksmen (flat roofs around the crossing, hunting rifles and shotguns)
  {
    std::vector<std::pair<float, u32>> order;
    for (size_t i = 0; i < city_->rooftops.size(); i++) {
      const Vec3& r = city_->rooftops[i];
      float d = length(Vec3(r.x, 0.f, r.z));
      if (d < 22.f || d > 110.f || r.y < 14.f) continue;
      order.push_back({d + 30.f * rnd(cfg_.seed, (u32)i), (u32)i});
    }
    std::sort(order.begin(), order.end());
    u32 made = 0;
    for (size_t k = 0; k < order.size() && made < nRoof; k++) {
      const Vec3 r = city_->rooftops[order[k].second];
      const Rect2 rc = city_->rooftopRects[order[k].second];
      // stand at the parapet that faces the crossing
      float ex = r.x < 0.f ? rc.x1 - 1.1f : rc.x0 + 1.1f;
      float ez = r.z < 0.f ? rc.z1 - 1.1f : rc.z0 + 1.1f;
      bool alongX = std::abs(r.x) > std::abs(r.z);
      for (int m = 0; m < 2 && made < nRoof; m++) {
        u32 seed = hashCombine(cfg_.seed, 7000u + (u32)made);
        float x = alongX ? ex : r.x + (m ? 1.6f : -1.6f), z = alongX ? r.z + (m ? 1.6f : -1.6f) : ez;
        float yaw = fatan2(-x, -z);
        u16 model = (made % 2u == 0) ? MODEL_VIG_LEADER : MODEL_VIG_SHOTGUN;
        u8 rflags = (u8)(AF_STATIC | AF_ELEVATED);
        if (made % 2u == 1u) rflags |= AF_KNEEL;
        u32 id = addDefender(model, x, z, yaw, r.y, rflags, seed);
        if (heroVig_ == 0 && made == 0) heroVig_ = (int)id;
        made++;
      }
    }
    if (heroVig_ == 0) heroVig_ = (int)std::min<size_t>(ag_.size() - 1, (size_t)nJ + 2u);
    ag_[(size_t)heroVig_].hp = 1e9f;
    ag_[(size_t)heroVig_].flags |= AF_HERO;
  }
  nDef_ = (u32)ag_.size();
  stats_.defendersTotal = nDef_;

  // gun posts: APC remote weapon stations and the helicopter door gun
  for (int i = 0; i < 2; i++) {
    GunPost g;
    g.vehicle = apcIdx_[i];
    g.kind = 0;
    g.weapon = W_LMG;
    g.seed = hashCombine(cfg_.seed, 8100u + (u32)i);
    g.cool = rnd(g.seed, 1);
    posts_.push_back(g);
  }
  if (cfg_.heliAndEvents) {
    heliIdx_ = veh(MODEL_HELI, Vec3(0.f, 70.f, -40.f), 0.f);
    heli_.vehicle = heliIdx_;
    heli_.active = true;
    GunPost g;
    g.vehicle = heliIdx_;
    g.kind = 1;
    g.weapon = W_LMG;
    g.seed = hashCombine(cfg_.seed, 8200u);
    posts_.push_back(g);
  }

  // ---- parked / abandoned vehicles from the city (the defence zones are cleared) -------------------------------------
  parkedActive_.assign(city_->parked.size(), 1);
  auto inClear = [&](float x, float z) {
    if (x > -22.f && x < 22.f && z > 12.f && z < 70.f) return true;
    if (std::abs(z) < 19.f && std::abs(x) > 28.f && std::abs(x) < 70.f) return true;
    if (x > -13.f && x < 13.f && z > -12.f && z < 12.f) return true;  // the scramble crossing itself
    return false;
  };
  u32 burning = 0;
  for (size_t i = 0; i < city_->parked.size(); i++) {
    const ParkedVehicle& p = city_->parked[i];
    if (inClear(p.x, p.z)) {
      parkedActive_[i] = 0;
      continue;
    }
    bool alongZ = std::abs(fsin(p.yaw)) < 0.7f;
    float hx = alongZ ? 1.0f : 2.4f, hz = alongZ ? 2.4f : 1.0f;
    blockFineRect(p.x - hx, p.z - hz, p.x + hx, p.z + hz, 0);
    blockCoarseRect(p.x - hx, p.z - hz, p.x + hx, p.z + hz, 0);
    if ((p.flags & INST_BURNING) && burning < 14u && std::abs(p.x) < 170.f && std::abs(p.z) < 170.f) {
      Emitter e;
      e.p = Vec3(p.x, 0.9f, p.z);
      e.fireRate = 9.f;
      e.smokeRate = 7.f;
      e.size = 1.0f;
      e.seed = hashCombine(cfg_.seed, 9500u + (u32)i);
      emitters_.push_back(e);
      burning++;
    }
  }

  // ---- flow fields: before and after the breach -----------------------------------------------------------------------
  buildFlow(0, seeds0);
  seeds1 = seeds0;
  for (u32 i = 0; i < nJ; i++) seeds1.push_back(Vec2(ag_[i].x, ag_[i].z));
  for (float x = -12.f; x <= 12.f; x += 2.f) seeds1.push_back(Vec2(x, kLineZ + 6.f));
  // the breach opens the western part of the barricade
  {
    std::vector<u8> saved = coarse_;
    blockCoarseRect(-15.2f, kLineZ - 0.5f, -7.5f, kLineZ + 0.5f, 1);
    buildFlow(1, seeds1);
    coarse_ = saved;
  }
  flowSet_ = 0;
}

void Sim::init(const CityData* city, const ModelLibrary* lib, const SimConfig& cfg) {
  city_ = city;
  lib_ = lib;
  cfg_ = cfg;
  time_ = 0;
  tick_ = 0;
  ag_.clear();
  veh_.clear();
  barriers_.clear();
  posts_.clear();
  emitters_.clear();
  roadX0_.clear();
  roadX1_.clear();
  roadZ0_.clear();
  roadZ1_.clear();
  for (const RoadLine& r : city->roadsX) {
    roadX0_.push_back(r.pos - r.carriage * 0.5f);
    roadX1_.push_back(r.pos + r.carriage * 0.5f);
  }
  for (const RoadLine& r : city->roadsZ) {
    roadZ0_.push_back(r.pos - r.carriage * 0.5f);
    roadZ1_.push_back(r.pos + r.carriage * 0.5f);
  }
  const int gn = city->gn;
  fineN_ = (int)std::round(2.f * city->half / fineCell_);
  fine_.assign((size_t)fineN_ * (size_t)fineN_, 1);
  coarse_.assign((size_t)gn * (size_t)gn, 1);
  for (const Rect2& b : city->buildings) {
    blockFineRect(b.x0 - 0.25f, b.z0 - 0.25f, b.x1 + 0.25f, b.z1 + 0.25f, 0);
    blockCoarseRect(b.x0 - 0.3f, b.z0 - 0.3f, b.x1 + 0.3f, b.z1 + 0.3f, 0);
  }
  // map border
  blockFineRect(city->g0, city->g0, city->g0 + 1.f, -city->g0, 0);
  blockFineRect(-city->g0 - 1.f, city->g0, -city->g0, -city->g0, 0);
  blockFineRect(city->g0, city->g0, -city->g0, city->g0 + 1.f, 0);
  blockFineRect(city->g0, -city->g0 - 1.f, -city->g0, -city->g0, 0);
  blockCoarseRect(city->g0, city->g0, city->g0 + 3.f, -city->g0, 0);
  blockCoarseRect(-city->g0 - 3.f, city->g0, -city->g0, -city->g0, 0);
  blockCoarseRect(city->g0, city->g0, -city->g0, city->g0 + 3.f, 0);
  blockCoarseRect(city->g0, -city->g0 - 3.f, -city->g0, -city->g0, 0);

  buildScenario();

  zFirst_ = nDef_;
  zSlots_ = cfg_.zombieMax + cfg_.corpseMax + 8u;
  ag_.resize((size_t)nDef_ + (size_t)zSlots_);
  freeList_.clear();
  freeList_.reserve(zSlots_);
  for (u32 i = zFirst_ + zSlots_; i-- > zFirst_ + 1;) freeList_.push_back(i);  // slot zFirst_ is reserved for the hero zombie
  heroZombie_ = (int)zFirst_;
  corpseQueue_.clear();
  corpseHead_ = 0;
  attackEv_.assign(ag_.size(), -1);
  shotRec_.assign(nDef_, ShotRec());
  shotQueue_.clear();
  shotQueue_.reserve(512);

  hashN_ = gn;
  hashStart_.assign((size_t)gn * (size_t)gn + 1, 0u);
  hashList_.assign(cfg_.zombieMax + 1024u, 0u);
  hashX_.assign(cfg_.zombieMax + 1024u, 0.f);
  hashZ_.assign(cfg_.zombieMax + 1024u, 0.f);
  defHashN_ = (int)std::ceil(2.f * city->half / 8.f) + 1;
  defStart_.assign((size_t)defHashN_ * (size_t)defHashN_ + 1, 0u);
  defCursor_.assign((size_t)defHashN_ * (size_t)defHashN_ + 1, 0u);
  defList_.assign(nDef_ + 8u, 0u);

  parts_.assign(cfg_.particleMax, Particle());
  partCursor_ = 0;
  lightFx_.clear();
  tracers_.clear();
  pendingEx_.clear();
  shakes_.clear();
  flash_ = 0.f;
  heroPhase_ = 0;
  heroT_ = 0.f;
  heliHeroW_ = 0.f;
  breached = false;
  spawnGate_ = 0;
  spawnAcc_ = 0.f;
  scriptTime_ = 0.f;
  nextVolley_ = 0;
  for (int i = 0; i < 2; i++) tankPlan_[i] = TankPlan();

  spawnInitialCrowd();
  rebuildHashes();
  stats_.defendersTotal = nDef_;
}

}  // namespace ob
