// Outbreak Bench - procedural Tokyo style city generator.
#include "assets/city.h"

#include <algorithm>
#include <cmath>

#include "assets/textures.h"

namespace ob {
namespace {

constexpr float kChunk = 64.f;
constexpr float kChunkOrigin = -448.f;
constexpr int kChunkN = 14;

struct Chunk {
  MeshBuilder base, detail;
};

struct Lot {
  float x0, z0, x1, z1;
  bool road[4];  // faces a road on the -X, +X, -Z, +Z side
};

struct Frame {  // facade side frame: local x = along the wall, y = up, z = outwards
  Vec3 a, right, out;
  float len;
  Mat34 m;
};

Frame sideFrame(const Lot& l, int s) {
  Frame f;
  switch (s) {
    case 0: f.a = Vec3(l.x0, 0, l.z1); f.right = Vec3(1, 0, 0); f.out = Vec3(0, 0, 1); f.len = l.x1 - l.x0; break;   // +Z
    case 1: f.a = Vec3(l.x1, 0, l.z0); f.right = Vec3(-1, 0, 0); f.out = Vec3(0, 0, -1); f.len = l.x1 - l.x0; break;  // -Z
    case 2: f.a = Vec3(l.x1, 0, l.z1); f.right = Vec3(0, 0, -1); f.out = Vec3(1, 0, 0); f.len = l.z1 - l.z0; break;   // +X
    default: f.a = Vec3(l.x0, 0, l.z0); f.right = Vec3(0, 0, 1); f.out = Vec3(-1, 0, 0); f.len = l.z1 - l.z0; break;  // -X
  }
  for (int i = 0; i < 3; i++) {
    float r = i == 0 ? f.right.x : (i == 1 ? f.right.y : f.right.z);
    float o = i == 0 ? f.out.x : (i == 1 ? f.out.y : f.out.z);
    f.m.r[i][0] = r;
    f.m.r[i][1] = i == 1 ? 1.f : 0.f;
    f.m.r[i][2] = o;
    f.m.r[i][3] = i == 0 ? f.a.x : (i == 1 ? f.a.y : f.a.z);
  }
  return f;
}
const int kSideOfRoadFlag[4] = {3, 2, 1, 0};  // road[0] (-X) -> side 3 (-X face), road[1] (+X) -> side 2, road[2] (-Z) -> side 1, road[3] (+Z) -> side 0

void S(MeshBuilder& mb, u32 hex, u8 mat = MAT_SOLID, u8 rough = 200, u8 emis = 0, u8 extra = 0) { mb.style = makeStyle(rgbHex(hex), mat, rough, emis, extra); }

struct World {
  CityData* out = nullptr;
  Rng rng{1};
  std::vector<Chunk> chunks;
  std::vector<MeshBuilder> sky;  // skyline sectors
  World() : chunks((size_t)kChunkN * kChunkN) {}
  Chunk& chunkAt(float x, float z) {
    int ix = clampi((int)std::floor((x - kChunkOrigin) / kChunk), 0, kChunkN - 1);
    int iz = clampi((int)std::floor((z - kChunkOrigin) / kChunk), 0, kChunkN - 1);
    return chunks[(size_t)iz * kChunkN + (size_t)ix];
  }
  MeshBuilder& base(float x, float z) { return chunkAt(x, z).base; }
  MeshBuilder& detail(float x, float z) { return chunkAt(x, z).detail; }
};

const u32 kWallPalette[] = {0xC9C4B8, 0xB5B0A4, 0xD8D2C4, 0x9C9A94, 0xA89C88, 0x8E8A84, 0xCFC8B8, 0xBDB5A5, 0x7E8387, 0xB9A58C, 0xA8B0A8, 0xD6CFC0, 0x8C7B6B, 0xC2B8A8, 0x6F7378};
const u32 kShopColors[] = {0xFFD9A0, 0xFFF1D6, 0xFFB070, 0xC8E8FF, 0xFFC0D8, 0xE8FFD8, 0xFFE8A0, 0xFF9A7A};
const u32 kAwning[] = {0xB02020, 0x1F5F8F, 0x207040, 0xC08020, 0x303030, 0x802060, 0xD0D0C0};

// quad pointing up at height y (counter clockwise seen from above)
void quadUp(MeshBuilder& mb, float x0, float z0, float x1, float z1, float y) { mb.quad({x0, y, z1}, {x1, y, z1}, {x1, y, z0}, {x0, y, z0}); }

// local frame helpers
void ovQuad(MeshBuilder& mb, float t0, float t1, float y0, float y1, float o) { mb.quad({t0, y0, o}, {t1, y0, o}, {t1, y1, o}, {t0, y1, o}); }

void signQuad(MeshBuilder& mb, int sign, Vec3 a, Vec3 b, Vec3 c, Vec3 d, u32 panel, u8 emis) {
  float u0, v0, u1, v1;
  signUV(sign, &u0, &v0, &u1, &v1);
  u8 extra = (u8)((kSigns[sign].colour & 7) | (kSigns[sign].flicker ? 8 : 0));
  S(mb, panel, MAT_SIGN, 120, emis, extra);
  mb.quadUV(a, b, c, d, Vec2(u0, v1), Vec2(u1, v1), Vec2(u1, v0), Vec2(u0, v0));
}

float signAspect(char kind) {
  switch (kind) {
    case 'h': return 4.f;
    case 'w': return 8.f;
    case 'v': return 0.25f;
    case 'b': return 4.f;
    default: return 1.f;
  }
}

// --------------------------------------------------------------------------------------------------------------------
// roads
struct Roads {
  std::vector<RoadLine> xs, zs;
};

void slab(MeshBuilder& mb, float x0, float z0, float x1, float z1, float h, u32 topCol, u32 sideCol) {
  S(mb, topCol, MAT_SIDEWALK, 220);
  quadUp(mb, x0, z0, x1, z1, h);
  S(mb, sideCol, MAT_CONCRETE, 230);
  mb.quad({x0, 0, z1}, {x1, 0, z1}, {x1, h, z1}, {x0, h, z1});
  mb.quad({x1, 0, z0}, {x0, 0, z0}, {x0, h, z0}, {x1, h, z0});
  mb.quad({x1, 0, z1}, {x1, 0, z0}, {x1, h, z0}, {x1, h, z1});
  mb.quad({x0, 0, z0}, {x0, 0, z1}, {x0, h, z1}, {x0, h, z0});
}

void paintRect(MeshBuilder& mb, float x0, float z0, float x1, float z1, float y, u32 col) {
  S(mb, col, MAT_PAINT, 150);
  quadUp(mb, x0, z0, x1, z1, y);
}

void zebraAlongZ(World& W, float xc, float width, float z0, float z1, u32 col) {  // bars parallel to Z, spread over x
  int n = (int)(width / 1.0f);
  for (int i = 0; i < n; i++) {
    float x = xc - width * 0.5f + 0.5f + (float)i * 1.0f;
    paintRect(W.base(x, (z0 + z1) * 0.5f), x - 0.27f, z0, x + 0.27f, z1, 0.014f, col);
  }
}
void zebraAlongX(World& W, float zc, float width, float x0, float x1, u32 col) {
  int n = (int)(width / 1.0f);
  for (int i = 0; i < n; i++) {
    float z = zc - width * 0.5f + 0.5f + (float)i * 1.0f;
    paintRect(W.base((x0 + x1) * 0.5f, z), x0, z - 0.27f, x1, z + 0.27f, 0.014f, col);
  }
}

void buildRoads(World& W, const Roads& R) {
  CityData& C = *W.out;
  const float half = 420.f;
  // asphalt, one quad per chunk
  for (int iz = 0; iz < kChunkN; iz++)
    for (int ix = 0; ix < kChunkN; ix++) {
      float x0 = kChunkOrigin + (float)ix * kChunk, z0 = kChunkOrigin + (float)iz * kChunk;
      Chunk& ch = W.chunks[(size_t)iz * kChunkN + (size_t)ix];
      S(ch.base, 0x3C3D40, MAT_ASPHALT, 220);
      quadUp(ch.base, x0, z0, x0 + kChunk, z0 + kChunk, 0.0f);
    }
  (void)half;
  const u32 white = 0xE8E8E0, yellow = 0xE0B820;
  // N-S roads: marks along z
  for (const RoadLine& rx : R.xs) {
    float hc = rx.carriage * 0.5f;
    for (size_t j = 0; j + 1 < R.zs.size(); j++) {
      float za = R.zs[j].pos + R.zs[j].carriage * 0.5f, zb = R.zs[j + 1].pos - R.zs[j + 1].carriage * 0.5f;
      // centre line
      if (rx.main) {
        paintRect(W.base(rx.pos, (za + zb) * 0.5f), rx.pos - 0.22f, za + 5.5f, rx.pos - 0.1f, zb - 5.5f, 0.012f, yellow);
        paintRect(W.base(rx.pos, (za + zb) * 0.5f), rx.pos + 0.1f, za + 5.5f, rx.pos + 0.22f, zb - 5.5f, 0.012f, yellow);
        for (int k = -1; k <= 1; k += 2)
          for (int l = 1; l <= 2; l++)
            for (float z = za + 6.f; z < zb - 8.f; z += 9.f) {
              float x = rx.pos + (float)k * 3.0f * (float)l;
              paintRect(W.base(x, z), x - 0.075f, z, x + 0.075f, z + 4.5f, 0.012f, white);
            }
        for (int k = -1; k <= 1; k += 2) paintRect(W.base(rx.pos, (za + zb) * 0.5f), rx.pos + (float)k * (hc - 0.45f) - 0.075f, za + 5.5f, rx.pos + (float)k * (hc - 0.45f) + 0.075f, zb - 5.5f, 0.012f, white);
      } else {
        for (float z = za + 5.f; z < zb - 7.f; z += 7.f) paintRect(W.base(rx.pos, z), rx.pos - 0.075f, z, rx.pos + 0.075f, z + 3.5f, 0.012f, white);
      }
      // crossings at both ends
      float bars = rx.carriage;
      zebraAlongZ(W, rx.pos, bars, za + 1.2f, za + 4.6f, white);
      zebraAlongZ(W, rx.pos, bars, zb - 4.6f, zb - 1.2f, white);
      paintRect(W.base(rx.pos, za), rx.pos - hc, za + 5.6f, rx.pos, za + 5.95f, 0.013f, white);
      paintRect(W.base(rx.pos, zb), rx.pos, zb - 5.95f, rx.pos + hc, zb - 5.6f, 0.013f, white);
    }
  }
  for (const RoadLine& rz : R.zs) {
    float hc = rz.carriage * 0.5f;
    for (size_t i = 0; i + 1 < R.xs.size(); i++) {
      float xa = R.xs[i].pos + R.xs[i].carriage * 0.5f, xb = R.xs[i + 1].pos - R.xs[i + 1].carriage * 0.5f;
      if (rz.main) {
        paintRect(W.base((xa + xb) * 0.5f, rz.pos), xa + 5.5f, rz.pos - 0.22f, xb - 5.5f, rz.pos - 0.1f, 0.012f, yellow);
        paintRect(W.base((xa + xb) * 0.5f, rz.pos), xa + 5.5f, rz.pos + 0.1f, xb - 5.5f, rz.pos + 0.22f, 0.012f, yellow);
        for (int k = -1; k <= 1; k += 2)
          for (int l = 1; l <= 2; l++)
            for (float x = xa + 6.f; x < xb - 8.f; x += 9.f) {
              float z = rz.pos + (float)k * 3.3f * (float)l;
              paintRect(W.base(x, z), x, z - 0.075f, x + 4.5f, z + 0.075f, 0.012f, white);
            }
        for (int k = -1; k <= 1; k += 2) paintRect(W.base((xa + xb) * 0.5f, rz.pos), xa + 5.5f, rz.pos + (float)k * (hc - 0.45f) - 0.075f, xb - 5.5f, rz.pos + (float)k * (hc - 0.45f) + 0.075f, 0.012f, white);
      } else {
        for (float x = xa + 5.f; x < xb - 7.f; x += 7.f) paintRect(W.base(x, rz.pos), x, rz.pos - 0.075f, x + 3.5f, rz.pos + 0.075f, 0.012f, white);
      }
      zebraAlongX(W, rz.pos, rz.carriage, xa + 1.2f, xa + 4.6f, white);
      zebraAlongX(W, rz.pos, rz.carriage, xb - 4.6f, xb - 1.2f, white);
      paintRect(W.base(xa, rz.pos), xa + 5.6f, rz.pos, xa + 5.95f, rz.pos + hc, 0.013f, white);
      paintRect(W.base(xb, rz.pos), xb - 5.95f, rz.pos - hc, xb - 5.6f, rz.pos, 0.013f, white);
    }
  }
  // scramble crossing diagonals at the main intersection
  {
    const RoadLine& mx = R.xs[0];
    (void)mx;
  }
  // diagonals: located at the intersection of the two main roads
  {
    float wx = 0, wz = 0;
    for (const RoadLine& r : R.xs) if (r.main) wx = r.carriage * 0.5f;
    for (const RoadLine& r : R.zs) if (r.main) wz = r.carriage * 0.5f;
    C.crossing = Vec3(0, 0, 0);
    for (int dsign = -1; dsign <= 1; dsign += 2) {
      Vec2 d((float)dsign * (wx - 1.5f), (wz - 1.5f));
      float len = length(d);
      Vec2 dn = d * (1.f / len);
      float ang = fatan2(dn.x, dn.y);  // yaw so that local +Z maps to the direction
      MeshBuilder& mb = W.base(0, 0);
      S(mb, white, MAT_PAINT, 150);
      for (float s = -len + 2.2f; s <= len - 2.2f; s += 1.0f) {
        mb.push(mat34FromQTS(qY(ang), Vec3(dn.x * s, 0.015f, dn.y * s), 1.f));
        mb.quad({-1.8f, 0, 0.27f}, {1.8f, 0, 0.27f}, {1.8f, 0, -0.27f}, {-1.8f, 0, -0.27f});
        mb.pop();
      }
    }
  }
}

// --------------------------------------------------------------------------------------------------------------------
// buildings
void addSignPanels(World& W, const Lot& lot, int side, Rng& rng, bool landmark) {
  Frame F = sideFrame(lot, side);
  Vec3 mid = F.a + F.right * (F.len * 0.5f);
  MeshBuilder& db = W.detail(mid.x, mid.z);
  MeshBuilder& bb = W.base(mid.x, mid.z);
  (void)bb;
  db.push(F.m);
  float t = 0.6f;
  int bay = 0;
  while (t < F.len - 2.5f) {
    float bw = rng.range(3.4f, 7.5f);
    bw = std::min(bw, F.len - 0.6f - t);
    if (bw < 2.4f) break;
    // lit shop window
    u32 sc = kShopColors[rng.next() % 8];
    S(db, sc, MAT_GLASS, 40, (u8)rng.irange(110, 200));
    ovQuad(db, t + 0.2f, t + bw - 0.2f, 0.25f, 3.2f, 0.06f);
    // pillars / frame
    S(db, 0x2A2B2E, MAT_METAL, 120);
    db.box(Vec3(t, 1.9f, 0.12f), Vec3(0.12f, 1.9f, 0.12f));
    db.box(Vec3(t + bw * 0.5f, 3.3f, 0.1f), Vec3(bw * 0.5f, 0.1f, 0.1f));
    // sign over the shop
    char kind = (bw > 5.8f && rng.chance(0.5f)) ? 'w' : 'h';
    int si = pickSign(kind, rng.next());
    if (si >= 0) {
      float sw = std::min(bw - 0.5f, kind == 'w' ? 6.2f : 4.2f);
      float sh = sw / signAspect(kind);
      float cx = t + bw * 0.5f;
      u32 panel = rng.chance(0.5f) ? 0x101018 : 0x301010;
      signQuad(db, si, Vec3(cx - sw * 0.5f, 3.55f, 0.16f), Vec3(cx + sw * 0.5f, 3.55f, 0.16f), Vec3(cx + sw * 0.5f, 3.55f + sh, 0.16f), Vec3(cx - sw * 0.5f, 3.55f + sh, 0.16f), panel, 230);
    }
    // awning
    if (rng.chance(0.4f)) {
      S(db, kAwning[rng.next() % 7], MAT_PAINT, 200);
      db.quad(Vec3(t + 0.2f, 3.2f, 1.25f), Vec3(t + bw - 0.2f, 3.2f, 1.25f), Vec3(t + bw - 0.2f, 3.55f, 0.1f), Vec3(t + 0.2f, 3.55f, 0.1f));
    }
    // vertical blade sign on the corner of some bays
    if (rng.chance(0.28f) && bay > 0) {
      int vi = pickSign('v', rng.next());
      if (vi >= 0) {
        float w = 0.9f, h = w * 4.f;
        float y0 = rng.range(4.2f, 6.f);
        float t0 = t + 0.05f;
        float o0 = 0.15f, o1 = 0.15f + w;
        u32 panel = 0x14101C;
        signQuad(db, vi, Vec3(t0, y0, o1), Vec3(t0, y0, o0), Vec3(t0, y0 + h, o0), Vec3(t0, y0 + h, o1), panel, 240);
        signQuad(db, vi, Vec3(t0, y0, o0), Vec3(t0, y0, o1), Vec3(t0, y0 + h, o1), Vec3(t0, y0 + h, o0), panel, 240);
        S(db, 0x222222, MAT_METAL, 120);
        db.box(Vec3(t0, y0 + h * 0.5f, 0.15f + w * 0.5f), Vec3(0.045f, h * 0.5f, w * 0.5f - 0.03f));
      }
    }
    t += bw;
    bay++;
  }
  // neon accent line along the top of the shop band for some buildings
  if (landmark || rng.chance(0.2f)) {
    u32 neon = rng.chance(0.5f) ? 0xFF3090 : 0x30D0FF;
    S(db, neon, MAT_EMISSIVE, 90, 255);
    db.box(Vec3(F.len * 0.5f, 3.35f, 0.14f), Vec3(F.len * 0.5f - 0.4f, 0.03f, 0.03f));
    W.out->lamps.push_back({F.a + F.right * (F.len * 0.5f) + Vec3(0, 3.5f, 0) + F.out * 1.0f, rgbHex(neon) * 2.0f, 10.f, 1});
  }
  db.pop();
}

void roofDetails(World& W, const Lot& lot, float H, Rng& rng, bool landmark) {
  MeshBuilder& db = W.detail((lot.x0 + lot.x1) * 0.5f, (lot.z0 + lot.z1) * 0.5f);
  float w = lot.x1 - lot.x0, d = lot.z1 - lot.z0;
  // parapet
  S(db, 0x9A9890, MAT_CONCRETE, 220);
  db.box(Vec3((lot.x0 + lot.x1) * 0.5f, H + 0.45f, lot.z1 - 0.15f), Vec3(w * 0.5f, 0.45f, 0.15f));
  db.box(Vec3((lot.x0 + lot.x1) * 0.5f, H + 0.45f, lot.z0 + 0.15f), Vec3(w * 0.5f, 0.45f, 0.15f));
  db.box(Vec3(lot.x0 + 0.15f, H + 0.45f, (lot.z0 + lot.z1) * 0.5f), Vec3(0.15f, 0.45f, d * 0.5f - 0.3f));
  db.box(Vec3(lot.x1 - 0.15f, H + 0.45f, (lot.z0 + lot.z1) * 0.5f), Vec3(0.15f, 0.45f, d * 0.5f - 0.3f));
  // stairwell
  float sx = rng.range(lot.x0 + 2.5f, lot.x1 - 4.5f), sz = rng.range(lot.z0 + 2.5f, lot.z1 - 4.5f);
  if (w > 8.f && d > 8.f) {
    S(db, 0xB0ACA0, MAT_CONCRETE, 220);
    db.box(Vec3(sx, H + 1.5f, sz), Vec3(1.8f, 1.5f, 1.4f));
  }
  // AC units
  int nAc = rng.irange(2, 6);
  for (int i = 0; i < nAc && w > 8.f && d > 8.f; i++) {
    float x = rng.range(lot.x0 + 1.f, lot.x1 - 2.f), z = rng.range(lot.z0 + 1.f, lot.z1 - 2.f);
    S(db, 0xC8CCCC, MAT_METAL, 150);
    db.box(Vec3(x, H + 0.55f, z), Vec3(0.9f, 0.55f, 0.6f));
    S(db, 0x303436, MAT_METAL, 160);
    db.box(Vec3(x, H + 0.6f, z + 0.605f), Vec3(0.45f, 0.4f, 0.01f));
  }
  // water tank
  if (rng.chance(0.4f) && w > 10.f && d > 10.f) {
    float x = rng.range(lot.x0 + 2.f, lot.x1 - 2.f), z = rng.range(lot.z0 + 2.f, lot.z1 - 2.f);
    S(db, 0x7A7870, MAT_METAL, 180);
    for (int i = 0; i < 4; i++) db.box(Vec3(x + (i % 2 ? 0.9f : -0.9f), H + 0.7f, z + (i / 2 ? 0.9f : -0.9f)), Vec3(0.08f, 0.7f, 0.08f));
    S(db, 0x9C9A92, MAT_METAL, 150);
    db.cylinder(Vec3(x, H + 1.4f, z), 2.0f, 1.25f, 1.25f, 10, true, true);
  }
  // antenna mast with red warning light
  if (rng.chance(landmark ? 1.f : 0.35f)) {
    float x = rng.range(lot.x0 + 2.f, lot.x1 - 2.f), z = rng.range(lot.z0 + 2.f, lot.z1 - 2.f);
    float h = rng.range(8.f, 22.f);
    S(db, 0xB0B0B0, MAT_METAL, 130);
    db.cylinder(Vec3(x, H, z), h, 0.22f, 0.06f, 6, false, true);
    S(db, 0xFF1810, MAT_EMISSIVE, 90, 255);
    db.sphere(Vec3(x, H + h + 0.1f, z), 0.22f, 6, 4);
    if (H > 40.f) W.out->lamps.push_back({Vec3(x, H + h + 0.1f, z), Vec3(3.0f, 0.15f, 0.1f), 14.f, 1});
  }
  // billboard on the roof edge for central buildings
  if (landmark || (H > 25.f && rng.chance(0.25f))) {
    int si = pickSign('b', rng.next());
    if (si >= 0) {
      float bw = std::min(w - 2.f, 14.f), bh = bw / 4.f;
      float cx = (lot.x0 + lot.x1) * 0.5f, z = lot.z1 - 1.2f;
      S(db, 0x1A1A1E, MAT_METAL, 160);
      db.box(Vec3(cx - bw * 0.35f, H + 1.2f, z), Vec3(0.12f, 1.2f, 0.12f));
      db.box(Vec3(cx + bw * 0.35f, H + 1.2f, z), Vec3(0.12f, 1.2f, 0.12f));
      signQuad(db, si, Vec3(cx - bw * 0.5f, H + 2.4f, z + 0.2f), Vec3(cx + bw * 0.5f, H + 2.4f, z + 0.2f), Vec3(cx + bw * 0.5f, H + 2.4f + bh, z + 0.2f), Vec3(cx - bw * 0.5f, H + 2.4f + bh, z + 0.2f), 0x080810, 255);
      S(db, 0x1A1A1E, MAT_METAL, 160);
      db.quad(Vec3(cx + bw * 0.5f, H + 2.4f, z - 0.2f), Vec3(cx - bw * 0.5f, H + 2.4f, z - 0.2f), Vec3(cx - bw * 0.5f, H + 2.4f + bh, z - 0.2f), Vec3(cx + bw * 0.5f, H + 2.4f + bh, z - 0.2f));
    }
  }
}

void addBuilding(World& W, const Lot& lot, float H, int style, u32 wall, bool landmark, bool lowRise) {
  Rng& rng = W.rng;
  CityData& C = *W.out;
  float cx = (lot.x0 + lot.x1) * 0.5f, cz = (lot.z0 + lot.z1) * 0.5f;
  MeshBuilder& mb = W.base(cx, cz);
  u8 seed = (u8)(rng.next() & 31);
  float H1 = H;
  Lot top = lot;
  bool setback = !lowRise && H > 36.f && rng.chance(0.6f);
  if (setback) {
    H1 = H * rng.range(0.45f, 0.65f);
    float inx = std::min(rng.range(2.5f, 6.f), (lot.x1 - lot.x0) * 0.3f), inz = std::min(rng.range(2.5f, 6.f), (lot.z1 - lot.z0) * 0.3f);
    top = {lot.x0 + inx, lot.z0 + inz, lot.x1 - inx, lot.z1 - inz, {false, false, false, false}};
  }
  auto shaft = [&](const Lot& l, float y0, float y1, u8 sty) {
    S(mb, wall, MAT_FACADE, 200, 0, (u8)(sty | (seed << 3)));
    mb.style.aoBottom = y0 == 0.f ? 0.55f : 1.f;
    mb.style.aoTop = 1.f;
    mb.style.aoY0 = 0.f;
    mb.style.aoY1 = 7.f;
    for (int s = 0; s < 4; s++) {
      Frame F = sideFrame(l, s);
      mb.push(F.m);
      // (uv in metres from the bottom-left corner; use the building's own ground as v origin)
      mb.quad(Vec3(0, y0, 0), Vec3(F.len, y0, 0), Vec3(F.len, y1, 0), Vec3(0, y1, 0), 0.f, y0);
      mb.pop();
    }
  };
  shaft(lot, 0.f, H1, (u8)style);
  S(mb, 0x55575A, MAT_ROOF, 220);
  quadUp(mb, lot.x0, lot.z0, lot.x1, lot.z1, H1);
  if (setback) {
    shaft(top, H1, H, (u8)style);
    S(mb, 0x55575A, MAT_ROOF, 220);
    quadUp(mb, top.x0, top.z0, top.x1, top.z1, H);
    // a ledge on the lower roof
    MeshBuilder& db = W.detail(cx, cz);
    S(db, 0x8E8C86, MAT_CONCRETE, 220);
    db.box(Vec3(cx, H1 + 0.15f, lot.z1 - 0.2f), Vec3((lot.x1 - lot.x0) * 0.5f, 0.15f, 0.2f));
  }
  roofDetails(W, top, H, rng, landmark);
  for (int r = 0; r < 4; r++)
    if (lot.road[r]) addSignPanels(W, lot, kSideOfRoadFlag[r], rng, landmark);
  C.buildings.push_back({lot.x0, lot.z0, lot.x1, lot.z1});
  C.buildingHeights.push_back(H);
  if (!setback && H >= 14.f && H <= 48.f && std::max(std::abs(cx), std::abs(cz)) < 140.f) {
    C.rooftops.push_back(Vec3(cx, H, cz));
    C.rooftopRects.push_back({lot.x0, lot.z0, lot.x1, lot.z1});
  }
}

// --------------------------------------------------------------------------------------------------------------------
void splitBlock(World& W, Lot lot, int depth, std::vector<Lot>& out) {
  float w = lot.x1 - lot.x0, d = lot.z1 - lot.z0;
  bool canX = w > 34.f, canZ = d > 34.f;
  bool stop = depth > 3 || (!canX && !canZ) || (w < 62.f && d < 62.f && W.rng.chance(0.35f));
  if (stop) {
    out.push_back(lot);
    return;
  }
  bool splitX = canX && (!canZ || w > d || (w == d && W.rng.chance(0.5f)));
  if (splitX) {
    float t = lot.x0 + w * W.rng.range(0.38f, 0.62f);
    Lot a = lot, b = lot;
    a.x1 = t;
    b.x0 = t;
    a.road[1] = false;
    b.road[0] = false;
    splitBlock(W, a, depth + 1, out);
    splitBlock(W, b, depth + 1, out);
  } else {
    float t = lot.z0 + d * W.rng.range(0.38f, 0.62f);
    Lot a = lot, b = lot;
    a.z1 = t;
    b.z0 = t;
    a.road[3] = false;
    b.road[2] = false;
    splitBlock(W, a, depth + 1, out);
    splitBlock(W, b, depth + 1, out);
  }
}

void treeAt(World& W, float x, float z, float h, Rng& rng) {
  MeshBuilder& db = W.detail(x, z);
  S(db, 0x4A3B2C, MAT_SOLID, 230);
  db.cylinder(Vec3(x, 0, z), h * 0.55f, 0.22f, 0.12f, 6, false, false);
  for (int i = 0; i < 4; i++) {
    float a = rng.range(0.f, kTwoPi), r = rng.range(0.f, h * 0.22f);
    float rad = rng.range(h * 0.28f, h * 0.38f);
    u32 g = rng.chance(0.5f) ? 0x4F7A38 : 0x5E8A3C;
    S(db, g, MAT_FOLIAGE, 230);
    db.ellipsoid(Vec3(x + r * fcos(a), h * 0.72f + rng.range(-0.5f, 0.8f), z + r * fsin(a)), Vec3(rad, rad * 0.8f, rad), 7, 5);
  }
}

void streetLamp(World& W, float x, float z, float dirX, float dirZ, bool main) {
  MeshBuilder& db = W.detail(x, z);
  float h = main ? 9.f : 7.5f;
  S(db, 0x55585A, MAT_METAL, 130);
  db.cylinder(Vec3(x, 0, z), h, 0.12f, 0.07f, 6, false, true);
  float ax = x + dirX * 2.2f, az = z + dirZ * 2.2f;
  db.capsule(Vec3(x, h, z), Vec3(ax, h + 0.1f, az), 0.05f, 0.05f, 5, 1, false, false);
  S(db, 0xFFF0D0, MAT_EMISSIVE, 90, 255);
  db.box(Vec3(ax, h - 0.05f, az), Vec3(0.45f, 0.06f, 0.2f));
  W.out->lamps.push_back({Vec3(ax, h - 0.3f, az), Vec3(2.4f, 2.0f, 1.5f), 18.f, 0});
}

void utilityPole(World& W, float x, float z, bool alongX) {
  MeshBuilder& db = W.detail(x, z);
  S(db, 0x8A8274, MAT_CONCRETE, 230);
  db.cylinder(Vec3(x, 0, z), 11.f, 0.17f, 0.11f, 7, false, true);
  S(db, 0x4A3B2C, MAT_SOLID, 230);
  if (alongX) db.box(Vec3(x, 10.2f, z), Vec3(1.4f, 0.07f, 0.07f));
  else db.box(Vec3(x, 10.2f, z), Vec3(0.07f, 0.07f, 1.4f));
  S(db, 0x6A6E70, MAT_METAL, 130);
  db.cylinder(Vec3(x + 0.35f, 8.2f, z), 0.9f, 0.22f, 0.22f, 7, true, true);  // transformer
}

void wire(World& W, Vec3 a, Vec3 b) {
  MeshBuilder& db = W.detail((a.x + b.x) * 0.5f, (a.z + b.z) * 0.5f);
  S(db, 0x101010, MAT_WIRE, 160);
  Vec3 prev = a;
  float len = length(b - a);
  int segs = std::max(3, (int)(len / 6.f));
  for (int i = 1; i <= segs; i++) {
    float t = (float)i / (float)segs;
    Vec3 p = lerp(a, b, t);
    p.y -= 4.f * t * (1.f - t) * len * 0.02f;
    Vec3 mid = (prev + p) * 0.5f;
    Vec3 dir = p - prev;
    float l = length(dir);
    db.push(mat34FromQTS(qlookRotation(dir / l, Vec3(0, 1, 0)), mid, 1.f));
    db.box(Vec3(0, 0, 0), Vec3(0.012f, 0.012f, l * 0.5f));
    db.pop();
    prev = p;
  }
}

void vending(World& W, float x, float z, int facing, Rng& rng) {  // facing: 0 +Z, 1 -Z, 2 +X, 3 -X
  MeshBuilder& db = W.detail(x, z);
  Lot l{x - 0.4f, z - 0.35f, x + 0.4f, z + 0.35f, {false, false, false, false}};
  Frame F = sideFrame(l, facing);
  db.push(F.m);
  S(db, 0xD8D8D8, MAT_METAL, 130);
  db.box(Vec3(F.len * 0.5f, 0.9f, -0.35f * 0 + 0.2f - 0.0f), Vec3(F.len * 0.5f, 0.9f, 0.3f * 0.0f + 0.35f));
  u32 c = rng.chance(0.5f) ? 0xE0F8FF : 0xFFE8C0;
  S(db, c, MAT_EMISSIVE, 80, (u8)rng.irange(140, 220));
  db.quad(Vec3(0.08f, 0.45f, 0.552f), Vec3(F.len - 0.08f, 0.45f, 0.552f), Vec3(F.len - 0.08f, 1.55f, 0.552f), Vec3(0.08f, 1.55f, 0.552f));
  db.pop();
  W.out->lamps.push_back({Vec3(x, 1.2f, z) + F.out * 0.9f, rgbHex(c) * 0.9f, 4.f, 1});
}

}  // namespace

void buildCity(CityData* out, u32 seed) {
  World W;
  W.out = out;
  W.rng = Rng(seed * 2654435761u + 17u, 11);
  Rng& rng = W.rng;

  // road network ----------------------------------------------------------------------------------------------------
  Roads R;
  const float xsPos[] = {-360, -270, -190, -105, 0, 100, 190, 280, 360};
  const float zsPos[] = {-360, -270, -180, -100, 0, 90, 180, 270, 360};
  for (float x : xsPos) {
    RoadLine r;
    r.pos = x;
    r.main = x == 0.f;
    r.carriage = r.main ? 18.f : 8.f;
    r.sidewalk = r.main ? 5.5f : 2.6f;
    if (x == -360.f || x == 360.f) { r.carriage = 8.f; r.sidewalk = 2.6f; }
    R.xs.push_back(r);
  }
  for (float z : zsPos) {
    RoadLine r;
    r.pos = z;
    r.main = z == 0.f;
    r.carriage = r.main ? 20.f : 8.f;
    r.sidewalk = r.main ? 5.5f : 2.6f;
    R.zs.push_back(r);
  }
  out->roadsX = R.xs;
  out->roadsZ = R.zs;
  buildRoads(W, R);

  // blocks -----------------------------------------------------------------------------------------------------------
  for (size_t i = 0; i + 1 < R.xs.size(); i++)
    for (size_t j = 0; j + 1 < R.zs.size(); j++) {
      const RoadLine &ra = R.xs[i], &rb = R.xs[i + 1], &rc = R.zs[j], &rd = R.zs[j + 1];
      float cx0 = ra.pos + ra.carriage * 0.5f, cx1 = rb.pos - rb.carriage * 0.5f;
      float cz0 = rc.pos + rc.carriage * 0.5f, cz1 = rd.pos - rd.carriage * 0.5f;
      float bx0 = cx0 + ra.sidewalk, bx1 = cx1 - rb.sidewalk, bz0 = cz0 + rc.sidewalk, bz1 = cz1 - rd.sidewalk;
      float mx = (cx0 + cx1) * 0.5f, mz = (cz0 + cz1) * 0.5f;
      MeshBuilder& sb = W.base(mx, mz);
      slab(sb, cx0, cz0, cx1, cz1, 0.15f, 0x8E8D88, 0x7A7973);
      // tactile paving strips on the main avenues and crossing approaches
      {
        MeshBuilder& db = W.detail(mx, mz);
        S(db, 0xC8A020, MAT_SIDEWALK, 200, 0, 1);
        const float y = 0.152f;
        db.quad({cx0 + 0.15f, y, cz1 - 0.1f}, {cx0 + 0.75f, y, cz1 - 0.1f}, {cx0 + 0.75f, y, cz0 + 0.1f}, {cx0 + 0.15f, y, cz0 + 0.1f});
        db.quad({cx1 - 0.75f, y, cz1 - 0.1f}, {cx1 - 0.15f, y, cz1 - 0.1f}, {cx1 - 0.15f, y, cz0 + 0.1f}, {cx1 - 0.75f, y, cz0 + 0.1f});
        db.quad({cx0 + 0.1f, y, cz0 + 0.75f}, {cx1 - 0.1f, y, cz0 + 0.75f}, {cx1 - 0.1f, y, cz0 + 0.15f}, {cx0 + 0.1f, y, cz0 + 0.15f});
        db.quad({cx0 + 0.1f, y, cz1 - 0.15f}, {cx1 - 0.1f, y, cz1 - 0.15f}, {cx1 - 0.1f, y, cz1 - 0.75f}, {cx0 + 0.1f, y, cz1 - 0.75f});
      }
      // building lots
      Lot block{bx0, bz0, bx1, bz1, {true, true, true, true}};
      std::vector<Lot> lots;
      splitBlock(W, block, 0, lots);
      for (Lot l : lots) {
        // alleys between lots (shrink faces that touch other lots)
        float g = 0.9f;
        if (!l.road[0]) l.x0 += g;
        if (!l.road[1]) l.x1 -= g;
        if (!l.road[2]) l.z0 += g;
        if (!l.road[3]) l.z1 -= g;
        float lw = l.x1 - l.x0, ld = l.z1 - l.z0;
        if (lw < 8.f || ld < 8.f) continue;
        float lcx = (l.x0 + l.x1) * 0.5f, lcz = (l.z0 + l.z1) * 0.5f;
        float dist = std::max(std::abs(lcx), std::abs(lcz)) / 360.f;
        float roll = rng.f();
        if (roll < 0.06f) {  // pocket park
          S(W.base(lcx, lcz), 0x4E6E3A, MAT_SOLID, 240);
          quadUp(W.base(lcx, lcz), l.x0, l.z0, l.x1, l.z1, 0.17f);
          for (int t = 0; t < 4; t++) treeAt(W, rng.range(l.x0 + 3, l.x1 - 3), rng.range(l.z0 + 3, l.z1 - 3), rng.range(7.f, 11.f), rng);
          continue;
        }
        if (roll < 0.12f) {  // parking lot
          S(W.base(lcx, lcz), 0x4A4B4E, MAT_ASPHALT, 220);
          quadUp(W.base(lcx, lcz), l.x0, l.z0, l.x1, l.z1, 0.17f);
          S(W.detail(lcx, lcz), 0xE8E8E0, MAT_PAINT, 150);
          for (float x = l.x0 + 3; x < l.x1 - 2; x += 2.7f) quadUp(W.detail(lcx, lcz), x - 0.05f, l.z0 + 1, x + 0.05f, std::min(l.z0 + 6.f, l.z1 - 1), 0.18f);
          int nc = rng.irange(2, 6);
          for (int c = 0; c < nc; c++) {
            ParkedVehicle pv;
            pv.model = (u16)(MODEL_CAR_SEDAN + rng.irange(0, 5));
            if (pv.model == MODEL_BUS) pv.model = MODEL_CAR_KEI;
            pv.x = l.x0 + 3.f + (float)c * 2.7f;
            pv.z = l.z0 + 3.8f;
            pv.yaw = 0.f;
            if (pv.x > l.x1 - 2.f) continue;
            pv.tint = packRGBA8(0.5f + 0.5f * rng.f(), 0.5f + 0.5f * rng.f(), 0.5f + 0.5f * rng.f(), 0.5f);
            out->parked.push_back(pv);
          }
          continue;
        }
        bool low = roll < 0.30f;
        float H;
        if (low) H = rng.range(7.f, 14.f);
        else {
          float target = lerpf(78.f, 14.f, std::pow(clampf(dist, 0.f, 1.f), 0.75f));
          H = target * rng.range(0.55f, 1.35f);
          H = std::max(H, 12.f);
        }
        if (lw < 12.f || ld < 12.f) H = std::min(H, 30.f);
        int style;
        if (H > 45.f) style = rng.chance(0.55f) ? 4 : (int)(rng.next() % 4);
        else if (low) style = (int)(rng.next() % 4);
        else style = (int)(rng.next() % 6);
        u32 wall = kWallPalette[rng.next() % 15];
        if (style == 4) wall = rng.chance(0.5f) ? 0x5C6B78 : 0x6C7A86;
        addBuilding(W, l, H, style, wall, false, low);
      }
    }

  // landmark buildings around the crossing: replace the generic building touching each corner
  // (they are added on top of the generic ones, and are taller / more elaborate)
  {
    struct LM { float sx, sz; float w, d, h; int style; u32 wall; };
    const LM lms[4] = {{+1, -1, 34, 30, 44, 1, 0xCFC6B4}, {-1, -1, 30, 26, 92, 4, 0x56626E}, {+1, +1, 30, 30, 62, 0, 0xB8B0A0}, {-1, +1, 36, 24, 30, 2, 0xC8B89C}};
    float mxw = 0, mzw = 0;
    for (auto& r : R.xs) if (r.main) mxw = r.carriage * 0.5f + r.sidewalk;
    for (auto& r : R.zs) if (r.main) mzw = r.carriage * 0.5f + r.sidewalk;
    for (const LM& l : lms) {
      Lot lot;
      lot.x0 = l.sx > 0 ? mxw + 0.3f : -mxw - l.w;
      lot.x1 = l.sx > 0 ? mxw + l.w : -mxw - 0.3f;
      lot.z0 = l.sz > 0 ? mzw + 0.3f : -mzw - l.d;
      lot.z1 = l.sz > 0 ? mzw + l.d : -mzw - 0.3f;
      lot.road[0] = l.sx > 0;
      lot.road[1] = l.sx < 0;
      lot.road[2] = l.sz > 0;
      lot.road[3] = l.sz < 0;
      addBuilding(W, lot, l.h, l.style, l.wall, true, false);
    }
    // huge LED vision screen on the north-east corner building facing the crossing
    int si = findSign("東都ビジョン");
    if (si < 0) si = pickSign('b', 3);
    Lot lot;
    lot.x0 = mxw + 0.3f; lot.x1 = mxw + 34.f; lot.z0 = -mzw - 30.f; lot.z1 = -mzw - 0.3f;
    MeshBuilder& db = W.detail(mxw + 1.f, -mzw - 10.f);
    signQuad(db, si, Vec3(mxw + 0.3f + 0.2f, 18.f, -mzw - 2.f), Vec3(mxw + 0.3f + 0.2f, 18.f, -mzw - 27.f), Vec3(mxw + 0.3f + 0.2f, 18.f + 6.25f, -mzw - 27.f), Vec3(mxw + 0.3f + 0.2f, 18.f + 6.25f, -mzw - 2.f), 0x06060C, 255);
    out->lamps.push_back({Vec3(mxw + 4.f, 20.f, -mzw - 14.f), Vec3(2.0f, 1.2f, 2.6f), 38.f, 1});
    (void)lot;
  }

  // street furniture -------------------------------------------------------------------------------------------------
  for (const RoadLine& rx : R.xs) {
    float edge = rx.carriage * 0.5f;
    for (float z = -350.f; z < 350.f; z += rx.main ? 28.f : 42.f) {
      bool nearIntersection = false;
      for (const RoadLine& rz : R.zs)
        if (std::abs(z - rz.pos) < rz.carriage * 0.5f + 3.f) nearIntersection = true;
      if (nearIntersection) continue;
      for (int s = -1; s <= 1; s += 2) {
        if (!rx.main && ((int)((z + 400.f) / 42.f) + (s > 0 ? 1 : 0)) % 2) continue;
        streetLamp(W, rx.pos + (float)s * (edge + 0.8f), z, -(float)s, 0.f, rx.main);
      }
      if (!rx.main && rng.chance(0.55f)) utilityPole(W, rx.pos - (edge + 1.0f), z + 5.f, false);
      if (rx.main) {
        // trees are shifted along the street: never plant one inside a cross street / intersection
        bool treeInRoad = false;
        for (const RoadLine& rz : R.zs)
          if (std::abs(z + 14.f - rz.pos) < rz.carriage * 0.5f + 5.f) treeInRoad = true;
        if (!treeInRoad)
          for (int s = -1; s <= 1; s += 2) treeAt(W, rx.pos + (float)s * (edge + 2.2f), z + 14.f, rng.range(8.f, 11.f), rng);
      }
    }
  }
  for (const RoadLine& rz : R.zs) {
    float edge = rz.carriage * 0.5f;
    for (float x = -350.f; x < 350.f; x += rz.main ? 28.f : 42.f) {
      bool nearIntersection = false;
      for (const RoadLine& rx : R.xs)
        if (std::abs(x - rx.pos) < rx.carriage * 0.5f + 3.f) nearIntersection = true;
      if (nearIntersection) continue;
      for (int s = -1; s <= 1; s += 2) {
        if (!rz.main && ((int)((x + 400.f) / 42.f) + (s > 0 ? 1 : 0)) % 2) continue;
        streetLamp(W, x, rz.pos + (float)s * (edge + 0.8f), 0.f, -(float)s, rz.main);
      }
      if (!rz.main && rng.chance(0.55f)) utilityPole(W, x + 5.f, rz.pos - (edge + 1.0f), true);
      if (rz.main) {
        bool treeInRoad = false;
        for (const RoadLine& rx : R.xs)
          if (std::abs(x + 14.f - rx.pos) < rx.carriage * 0.5f + 5.f) treeInRoad = true;
        if (!treeInRoad)
          for (int s = -1; s <= 1; s += 2) treeAt(W, x + 14.f, rz.pos + (float)s * (edge + 2.2f), rng.range(8.f, 11.f), rng);
      }
    }
  }
  // wires between utility poles along side streets
  for (const RoadLine& rx : R.xs) {
    if (rx.main) continue;
    float xp = rx.pos - (rx.carriage * 0.5f + 1.0f);
    for (float z = -340.f; z < 330.f; z += 42.f) {
      bool ok = true;
      for (const RoadLine& rz : R.zs)
        if (std::abs(z + 5.f - rz.pos) < rz.carriage * 0.5f + 6.f || std::abs(z + 47.f - rz.pos) < rz.carriage * 0.5f + 6.f) ok = false;
      if (!ok) continue;
      for (int k = 0; k < 3; k++) wire(W, Vec3(xp - 1.2f + 1.2f * (float)k, 10.2f, z + 5.f), Vec3(xp - 1.2f + 1.2f * (float)k, 10.2f, z + 47.f));
    }
  }
  // traffic signals at the scramble crossing
  {
    float mxw = 0, mzw = 0;
    for (auto& r : R.xs) if (r.main) mxw = r.carriage * 0.5f + 0.6f;
    for (auto& r : R.zs) if (r.main) mzw = r.carriage * 0.5f + 0.6f;
    for (int sx = -1; sx <= 1; sx += 2)
      for (int sz = -1; sz <= 1; sz += 2) {
        float x = (float)sx * mxw, z = (float)sz * mzw;
        MeshBuilder& db = W.detail(x, z);
        S(db, 0x3A3C3E, MAT_METAL, 130);
        db.cylinder(Vec3(x, 0, z), 5.2f, 0.09f, 0.07f, 6, false, true);
        db.box(Vec3(x, 5.0f, z - (float)sz * 0.15f), Vec3(0.2f, 0.55f, 0.15f));
        bool red = (sx * sz) > 0;
        S(db, red ? 0xFF2010 : 0x20FF80, MAT_EMISSIVE, 90, 255);
        db.box(Vec3(x, red ? 5.3f : 4.7f, z - (float)sz * 0.32f), Vec3(0.12f, 0.12f, 0.02f));
        out->lamps.push_back({Vec3(x, red ? 5.3f : 4.7f, z - (float)sz * 0.6f), red ? Vec3(2.4f, 0.2f, 0.1f) : Vec3(0.2f, 2.0f, 0.8f), 7.f, (u8)(red ? 2 : 3)});
      }
  }
  // vending machines along some building bases
  for (size_t i = 0; i < out->buildings.size(); i++) {
    if (!rng.chance(0.25f)) continue;
    const Rect2& b = out->buildings[i];
    if (std::max(std::abs(b.x0), std::abs(b.z0)) > 200.f) continue;
    float x = rng.range(b.x0 + 2.f, b.x1 - 2.f);
    vending(W, x, b.z1 + 0.45f, 0, rng);
  }

  // elevated railway and pedestrian bridge ----------------------------------------------------------------------------
  {
    const float vz = out->viaductZ, vy = out->viaductY;
    for (float x = -400.f; x < 400.f; x += 18.f) {
      MeshBuilder& db = W.base(x, vz);
      bool inAvenue = std::abs(x) < 20.f;
      if (!inAvenue) {
        S(db, 0x8E8C86, MAT_CONCRETE, 230);
        for (int s = -1; s <= 1; s += 2) db.box(Vec3(x, vy * 0.5f, vz + (float)s * 5.6f), Vec3(0.8f, vy * 0.5f, 0.8f));
        db.box(Vec3(x, vy - 0.4f, vz), Vec3(1.0f, 0.8f, 7.0f));
      }
    }
    for (float x0 = -420.f; x0 < 420.f; x0 += 64.f) {
      MeshBuilder& db = W.base(x0 + 32.f, vz);
      S(db, 0x9A9890, MAT_CONCRETE, 230);
      db.box(Vec3(x0 + 32.f, vy + 0.3f, vz), Vec3(32.f, 0.9f, 4.2f));
      S(db, 0x5A5C5E, MAT_METAL, 160);
      for (int s = -1; s <= 1; s += 2) db.box(Vec3(x0 + 32.f, vy + 1.4f, vz + (float)s * 4.1f), Vec3(32.f, 0.35f, 0.1f));
      S(db, 0x707070, MAT_METAL, 150);
      for (int s = -1; s <= 1; s += 2) db.box(Vec3(x0 + 32.f, vy + 1.25f, vz + (float)s * 0.8f), Vec3(32.f, 0.04f, 0.05f));
    }
    // a stopped commuter train spanning the main avenue
    for (int c = 0; c < 4; c++) {
      float zc = vz, xc = -42.f + (float)c * 21.f;
      MeshBuilder& db = W.base(xc, zc);
      S(db, 0xDADADA, MAT_PAINT, 140);
      db.box(Vec3(xc, vy + 2.7f, zc), Vec3(10.0f, 1.65f, 1.45f));
      S(db, 0x20A060, MAT_PAINT, 140);
      db.box(Vec3(xc, vy + 1.6f, zc), Vec3(10.02f, 0.18f, 1.46f));
      S(db, 0xFFF2C8, MAT_EMISSIVE, 100, 190);
      for (int w = 0; w < 6; w++)
        for (int s = -1; s <= 1; s += 2) db.box(Vec3(xc - 8.0f + (float)w * 3.2f, vy + 2.95f, zc + (float)s * 1.46f), Vec3(1.1f, 0.5f, 0.012f));
      S(db, 0x202224, MAT_METAL, 150);
      db.box(Vec3(xc, vy + 0.95f, zc), Vec3(9.0f, 0.35f, 1.1f));
    }
    out->lamps.push_back({Vec3(0, vy + 3.2f, vz + 3.0f), Vec3(2.0f, 2.0f, 1.6f), 24.f, 1});
    // pedestrian bridge over the main avenue
    const float bz = out->bridgeZ, by = out->bridgeY;
    float hw = 14.f;
    MeshBuilder& db = W.base(0, bz);
    S(db, 0x9A9890, MAT_CONCRETE, 230);
    db.box(Vec3(0, by, bz), Vec3(hw + 5.f, 0.25f, 1.8f));
    S(db, 0x4A5A6A, MAT_METAL, 150);
    for (int s = -1; s <= 1; s += 2) db.box(Vec3(0, by + 0.65f, bz + (float)s * 1.7f), Vec3(hw + 5.f, 0.5f, 0.05f));
    S(db, 0x888888, MAT_METAL, 150);
    for (int s = -1; s <= 1; s += 2)
      for (int i = -1; i <= 1; i += 2) db.box(Vec3((float)i * hw, by * 0.5f - 0.1f, bz + (float)s * 1.2f), Vec3(0.18f, by * 0.5f, 0.18f));
    S(db, 0x4A5A6A, MAT_METAL, 150);
    db.box(Vec3(0, by + 2.1f, bz), Vec3(hw + 5.f, 0.08f, 2.0f));
    for (int i = -4; i <= 4; i++) db.box(Vec3((float)i * 3.2f, by + 1.1f, bz - 1.7f), Vec3(0.04f, 1.0f, 0.04f));
    out->lamps.push_back({Vec3(0, by + 1.8f, bz), Vec3(2.0f, 2.0f, 2.3f), 14.f, 1});
  }

  // abandoned and parked vehicles --------------------------------------------------------------------------------------
  auto roadVehicle = [&](float x, float z, float yaw) {
    ParkedVehicle pv;
    float r = rng.f();
    pv.model = (u16)(r < 0.5f ? MODEL_CAR_SEDAN : (r < 0.62f ? MODEL_CAR_TAXI : (r < 0.76f ? MODEL_CAR_KEI : (r < 0.86f ? MODEL_VAN : (r < 0.93f ? MODEL_POLICE : MODEL_BUS)))));
    pv.x = x;
    pv.z = z;
    pv.yaw = yaw;
    pv.tint = packRGBA8(0.42f + 0.58f * rng.f(), 0.42f + 0.58f * rng.f(), 0.42f + 0.58f * rng.f(), 0.5f);
    if (pv.model == MODEL_CAR_TAXI || pv.model == MODEL_POLICE) pv.tint = 0x80808080u;
    if (rng.chance(0.18f)) pv.flags |= INST_CORPSE | INST_BURNING;
    else if (rng.chance(0.3f)) pv.flags |= INST_LIGHTS_ON;
    out->parked.push_back(pv);
  };
  for (const RoadLine& rx : R.xs)
    for (float z = -340.f; z < 340.f; z += rx.main ? 11.f : 9.f) {
      bool inter = false;
      for (const RoadLine& rz : R.zs)
        if (std::abs(z - rz.pos) < rz.carriage * 0.5f + 7.f) inter = true;
      if (inter) continue;
      if (rx.main) {
        if (rng.chance(0.20f)) roadVehicle(rx.pos + rng.range(-7.5f, 7.5f), z + rng.range(-2.f, 2.f), (rng.chance(0.5f) ? 0.f : kPi) + rng.range(-0.25f, 0.25f));
      } else {
        if (rng.chance(0.30f)) roadVehicle(rx.pos + (rng.chance(0.5f) ? -1.f : 1.f) * 2.6f, z, rng.chance(0.5f) ? 0.f : kPi);
      }
    }
  for (const RoadLine& rz : R.zs)
    for (float x = -340.f; x < 340.f; x += rz.main ? 11.f : 9.f) {
      bool inter = false;
      for (const RoadLine& rx : R.xs)
        if (std::abs(x - rx.pos) < rx.carriage * 0.5f + 7.f) inter = true;
      if (inter) continue;
      if (rz.main) {
        if (rng.chance(0.20f)) roadVehicle(x + rng.range(-2.f, 2.f), rz.pos + rng.range(-8.f, 8.f), (rng.chance(0.5f) ? kHalfPi : -kHalfPi) + rng.range(-0.25f, 0.25f));
      } else {
        if (rng.chance(0.30f)) roadVehicle(x, rz.pos + (rng.chance(0.5f) ? -1.f : 1.f) * 2.6f, rng.chance(0.5f) ? kHalfPi : -kHalfPi);
      }
    }

  // skyline ring and outer ground ---------------------------------------------------------------------------------------
  W.sky.resize(8);
  {
    Rng sr(seed + 999, 5);
    for (int i = 0; i < 260; i++) {
      float a = sr.range(0.f, kTwoPi), r = sr.range(430.f, 1300.f);
      float x = r * fcos(a), z = r * fsin(a);
      float w = sr.range(18.f, 60.f), d = sr.range(18.f, 60.f);
      float h = sr.range(35.f, 220.f) * (1.f - 0.45f * (r - 430.f) / 870.f);
      u32 wall = sr.chance(0.5f) ? 0x56626E : kWallPalette[sr.next() % 15];
      MeshBuilder& mb = W.sky[(size_t)(((int)((a / kTwoPi) * 8.f)) & 7)];
      u8 sty = (u8)(sr.chance(0.6f) ? 4 : sr.next() % 6);
      u8 sd = (u8)(sr.next() & 31);
      S(mb, wall, MAT_FACADE, 200, 0, (u8)(sty | (sd << 3)));
      mb.style.aoBottom = 0.7f;
      mb.style.aoTop = 1.f;
      mb.style.aoY0 = 0.f;
      mb.style.aoY1 = 30.f;
      Lot l{x - w * 0.5f, z - d * 0.5f, x + w * 0.5f, z + d * 0.5f, {false, false, false, false}};
      for (int s = 0; s < 4; s++) {
        Frame F = sideFrame(l, s);
        mb.push(F.m);
        mb.quad(Vec3(0, 0, 0), Vec3(F.len, 0, 0), Vec3(F.len, h, 0), Vec3(0, h, 0));
        mb.pop();
      }
      S(mb, 0x55575A, MAT_ROOF, 220);
      quadUp(mb, l.x0, l.z0, l.x1, l.z1, h);
      if (sr.chance(0.4f)) {
        S(mb, 0xFF1810, MAT_EMISSIVE, 90, 255);
        mb.box(Vec3(x, h + 3.f, z), Vec3(0.5f, 3.f, 0.5f));
      }
    }
    MeshBuilder& g = W.sky[0];
    S(g, 0x2E2F30, MAT_CONCRETE, 230);
    quadUp(g, -2400.f, -2400.f, 2400.f, 2400.f, -0.05f);
  }

  // walk grid ----------------------------------------------------------------------------------------------------------
  out->cell = 2.f;
  out->g0 = -out->half;
  out->gn = (int)(2.f * out->half / out->cell);
  out->walk.assign((size_t)out->gn * (size_t)out->gn, 1);
  auto block = [&](float x0, float z0, float x1, float z1) {
    int ix0 = std::max(0, (int)std::floor((x0 - out->g0) / out->cell)), ix1 = std::min(out->gn - 1, (int)std::floor((x1 - out->g0) / out->cell));
    int iz0 = std::max(0, (int)std::floor((z0 - out->g0) / out->cell)), iz1 = std::min(out->gn - 1, (int)std::floor((z1 - out->g0) / out->cell));
    for (int iz = iz0; iz <= iz1; iz++)
      for (int ix = ix0; ix <= ix1; ix++) out->walk[(size_t)iz * (size_t)out->gn + (size_t)ix] = 0;
  };
  for (const Rect2& b : out->buildings) block(b.x0 - 0.3f, b.z0 - 0.3f, b.x1 + 0.3f, b.z1 + 0.3f);
  for (const ParkedVehicle& v : out->parked) {
    bool alongZ = std::abs(fsin(v.yaw)) < 0.7f;
    float hx = alongZ ? 1.0f : 2.4f, hz = alongZ ? 2.4f : 1.0f;
    block(v.x - hx, v.z - hz, v.x + hx, v.z + hz);
  }
  // viaduct piers are small; the pedestrian bridge stairs are decorative

  // flush chunks into the scene ---------------------------------------------------------------------------------------
  StaticSceneData& sd = out->scene;
  for (Chunk& ch : W.chunks) {
    if (ch.base.idx.empty() && ch.detail.idx.empty()) continue;
    StaticChunk sc;
    AABB bb = ch.base.bounds();
    AABB bd = ch.detail.bounds();
    if (bd.valid()) bb.expand(bd);
    sc.mn = bb.mn - Vec3(0.5f);
    sc.mx = bb.mx + Vec3(0.5f);
    sc.firstIndex = ch.base.appendToStatic(sd);
    sc.baseCount = (u32)ch.base.idx.size();
    if (!ch.detail.idx.empty()) ch.detail.appendToStatic(sd);
    sc.detailCount = (u32)ch.detail.idx.size();
    sd.chunks.push_back(sc);
  }
  for (MeshBuilder& mb : W.sky) {
    if (mb.idx.empty()) continue;
    StaticChunk sc;
    AABB bb = mb.bounds();
    sc.mn = bb.mn - Vec3(0.5f);
    sc.mx = bb.mx + Vec3(0.5f);
    sc.firstIndex = mb.appendToStatic(sd);
    sc.baseCount = (u32)mb.idx.size();
    sc.detailCount = 0;
    sd.chunks.push_back(sc);
  }
  out->vertexCount = (u32)sd.verts.size();
  out->triangleCount = (u32)sd.indices.size() / 3;
  out->chunkCount = (u32)sd.chunks.size();
}

}  // namespace ob
