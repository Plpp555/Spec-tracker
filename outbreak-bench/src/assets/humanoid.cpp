// Outbreak Bench - procedural humanoid models (civilians/zombies, JSDF soldiers, neighbourhood watch) and weapons.
// Every character shares the 18 bone skeleton from rig.h; the geometry is generated for three levels of detail.
#include <algorithm>
#include <cmath>
#include <vector>

#include "assets/mesh_builder.h"
#include "assets/models.h"
#include "assets/rig.h"

namespace ob {

enum TopKind { T_SHIRT, T_SUIT, T_TSHIRT, T_HOODIE, T_COVERALL, T_CHEF, T_JACKET, T_CARDIGAN };
enum BottomKind { BT_TROUSERS, BT_SKIRT, BT_SHORTS };
enum HatKind { H_NONE, H_HARDHAT, H_HELMET, H_CAP, H_TOQUE };
enum PackKind { P_NONE, P_ASSAULT, P_DELIVERY };

struct HumanoidSpec {
  const char* name;
  bool female;
  float build;  // radius multiplier (0.9 slim .. 1.15 stocky)
  u32 skin;
  u32 hair;
  int hairStyle;  // 0 bald, 1 short, 2 long, 3 bun, 4 side part, 5 short grey
  int top;
  u32 topCol, topCol2;  // jacket / shirt, accent
  int bottom;
  u32 botCol;
  u32 shoe;
  int hat;
  u32 hatCol;
  bool vest;
  int pack;
  u32 packCol;
  bool tie;
  bool armband;
  bool hiVis;
  bool glasses;
  bool camo;
  bool gloves;
  bool apron;
  WeaponType weapon;
};

namespace {

const HumanoidSpec kSpecs[MODEL_HUMANOID_END] = {
    // name, female, build, skin, hair, hairStyle, top, topCol, topCol2, bottom, botCol, shoe, hat, hatCol, vest, pack, packCol, tie, armband, hiVis, glasses, camo, gloves, apron, weapon
    {"zombie_salaryman", false, 1.00f, 0xD9AA8E, 0x15120F, 4, T_SUIT, 0x2A2E39, 0xE9E9E9, BT_TROUSERS, 0x2A2E39, 0x141414, H_NONE, 0, false, P_NONE, 0, true, false, false, false, false, false, false, W_NONE},
    {"zombie_office", true, 0.95f, 0xE2B79C, 0x1A1210, 3, T_SUIT, 0x3B3F4B, 0xF1F1F1, BT_SKIRT, 0x3B3F4B, 0x1A1A1A, H_NONE, 0, false, P_NONE, 0, false, false, false, false, false, false, false, W_NONE},
    {"zombie_casual_m", false, 1.05f, 0xD6A586, 0x2A1E14, 1, T_TSHIRT, 0x4F76B0, 0xFFFFFF, BT_TROUSERS, 0x3B4F7A, 0xDDDDDD, H_NONE, 0, false, P_NONE, 0, false, false, false, false, false, false, false, W_NONE},
    {"zombie_casual_f", true, 0.95f, 0xE0B496, 0x2C1B12, 2, T_HOODIE, 0xC47A8E, 0xFFFFFF, BT_TROUSERS, 0x2F3138, 0xEEEEEE, H_NONE, 0, false, P_NONE, 0, false, false, false, false, false, false, false, W_NONE},
    {"zombie_worker", false, 1.12f, 0xCB9A78, 0x1A1410, 1, T_COVERALL, 0x4F6A8A, 0xC8D2DC, BT_TROUSERS, 0x4F6A8A, 0x4A3A28, H_HARDHAT, 0xE8C020, false, P_NONE, 0, false, false, true, false, false, true, false, W_NONE},
    {"zombie_chef", false, 1.05f, 0xD9AA8E, 0x15120F, 0, T_CHEF, 0xF2F2F2, 0xF2F2F2, BT_TROUSERS, 0x34363A, 0x111111, H_TOQUE, 0xF5F5F5, false, P_NONE, 0, false, false, false, false, false, false, true, W_NONE},
    {"zombie_courier", false, 1.00f, 0xD5A484, 0x1C140E, 1, T_JACKET, 0x1E93AB, 0xFFFFFF, BT_TROUSERS, 0x2A2F3A, 0x1A1A1A, H_CAP, 0x1E93AB, false, P_DELIVERY, 0x1E93AB, false, false, false, false, false, false, false, W_NONE},
    {"zombie_elder", false, 0.95f, 0xD2A688, 0xA9A9A9, 5, T_CARDIGAN, 0x8A6F4E, 0xE6E0D0, BT_TROUSERS, 0x5A5448, 0x3A3028, H_NONE, 0, false, P_NONE, 0, false, false, false, true, false, false, false, W_NONE},
    // JSDF
    {"jsdf_rifle", false, 1.00f, 0xD2A07E, 0x14110E, 1, T_COVERALL, 0x4A5A33, 0x4A5A33, BT_TROUSERS, 0x4A5A33, 0x1B1712, H_HELMET, 0x4A5A33, true, P_ASSAULT, 0x3F4A32, false, false, false, false, true, true, false, W_RIFLE},
    {"jsdf_lmg", false, 1.10f, 0xCB9A78, 0x14110E, 1, T_COVERALL, 0x4A5A33, 0x4A5A33, BT_TROUSERS, 0x4A5A33, 0x1B1712, H_HELMET, 0x4A5A33, true, P_ASSAULT, 0x3F4A32, false, false, false, false, true, true, false, W_LMG},
    {"jsdf_officer", false, 1.00f, 0xD6A584, 0x14110E, 1, T_COVERALL, 0x4A5A33, 0x4A5A33, BT_TROUSERS, 0x4A5A33, 0x1B1712, H_CAP, 0x4A5A33, false, P_NONE, 0, false, false, false, true, true, true, false, W_PISTOL},
    // neighbourhood watch
    {"vigilante_shotgun", false, 1.08f, 0xD2A482, 0x1A1410, 1, T_JACKET, 0x5F7088, 0xD9DCDF, BT_TROUSERS, 0x3C4F78, 0x4A3A28, H_HARDHAT, 0xEDEDED, false, P_NONE, 0, false, true, true, false, false, true, false, W_SHOTGUN},
    {"vigilante_rifle", false, 1.00f, 0xD8AA8C, 0x211812, 1, T_HOODIE, 0x435040, 0xFFFFFF, BT_TROUSERS, 0x37363B, 0x2A241E, H_CAP, 0x2F3A2A, false, P_NONE, 0, false, true, false, false, false, true, false, W_RIFLE},
    {"vigilante_leader", false, 0.98f, 0xD3A584, 0x7A7A7A, 5, T_JACKET, 0x2A3A5A, 0xE9E9E9, BT_TROUSERS, 0x4B4A46, 0x2A241E, H_CAP, 0x20304A, false, P_NONE, 0, false, true, false, true, false, false, false, W_HUNTING},
};

struct LodP {
  int segLimb, ringLimb, segTorso, segHead, ringHead;
  bool face, detail, caps;
};
const LodP kLod[3] = {{8, 2, 12, 12, 8, true, true, true}, {6, 1, 8, 8, 5, false, true, true}, {4, 1, 6, 6, 3, false, false, false}};

struct Ctx {
  MeshBuilder& mb;
  const HumanoidSpec& S;
  const LodP& P;
  int lod;
};

void st(Ctx& c, u32 hex, u8 slot, u8 rough = 200, u8 extra = 0, u8 emis = 0) {
  Style& s = c.mb.style;
  s.color = hexColor(hex);
  s.slot = slot;
  s.rough = rough;
  s.extra = extra;
  s.emis = emis;
  s.mat = MAT_SOLID;
}
void rigid(Ctx& c, int b) {
  Style& s = c.mb.style;
  s.bone0 = (u8)b;
  s.bone1 = (u8)b;
  s.ramp = false;
}
void ramp(Ctx& c, int a, int b, Vec3 origin, Vec3 dir, float len) {
  Style& s = c.mb.style;
  s.bone0 = (u8)a;
  s.bone1 = (u8)b;
  s.ramp = true;
  s.rampOrigin = origin;
  s.rampDir = normalize(dir);
  s.rampLen = len;
}
void aoRamp(Ctx& c, float bottom, float top, float y0, float y1) {
  Style& s = c.mb.style;
  s.aoBottom = bottom;
  s.aoTop = top;
  s.aoY0 = y0;
  s.aoY1 = y1;
}
void aoOff(Ctx& c) {
  Style& s = c.mb.style;
  s.aoBottom = s.aoTop = 1.f;
  s.ao = 1.f;
}

// local frame helpers -----------------------------------------------------------------------------------------------
Mat34 scaleXZ(float sx, float sz, Vec3 t) {
  Mat34 m;
  m.r[0][0] = sx;
  m.r[2][2] = sz;
  m.r[0][3] = t.x;
  m.r[1][3] = t.y;
  m.r[2][3] = t.z;
  return m;
}
// cylinder along +Z from z0 to z1
void zcyl(MeshBuilder& mb, float x, float y, float z0, float z1, float r0, float r1, int segs, bool c0 = true, bool c1 = true) {
  mb.push(mat34FromQTS(qX(kHalfPi), Vec3(x, y, z0), 1.f));
  mb.cylinder(Vec3(0, 0, 0), z1 - z0, r0, r1, segs, c0, c1);
  mb.pop();
}
// ellipse-section lathe: profile = (relative radius, y)
void eLathe(MeshBuilder& mb, float rx, float rz, Vec3 centre, const std::vector<Vec2>& prof, int segs) {
  mb.push(scaleXZ(rx, rz, centre));
  mb.lathe(prof, segs, true);
  mb.pop();
}

// ------------------------------------------------------------------------------------------------------------------
// torso, neck, head
void buildTorso(Ctx& c) {
  MeshBuilder& mb = c.mb;
  const HumanoidSpec& S = c.S;
  const float b = S.build;
  const bool fem = S.female;
  const float rx = 0.172f * b, rz = 0.108f * b;
  const int segs = c.P.segTorso;
  const float chestScale = fem ? 0.90f : 1.0f;
  const float waistScale = fem ? 0.80f : 0.84f;
  const float hipScale = fem ? 0.98f : 0.92f;

  u8 extra = S.camo ? 1 : 0;
  u32 col = S.top == T_CHEF ? 0xF2F2F2 : S.topCol;
  u8 slot = SLOT_CLOTH1;
  st(c, col, slot, 215, extra);
  aoRamp(c, 0.72f, 1.0f, 0.88f, 1.30f);

  // pelvis / belly (pelvis -> spine)
  std::vector<Vec2> A = {{0.f, 0.86f}, {0.62f, 0.865f}, {0.94f * hipScale, 0.90f}, {1.0f * hipScale, 0.95f}, {0.96f * hipScale, 1.02f}, {waistScale + 0.03f, 1.10f}};
  // waist -> chest (spine -> chest)
  std::vector<Vec2> B = {{waistScale + 0.03f, 1.10f}, {waistScale, 1.16f}, {waistScale + 0.05f, 1.23f}, {0.94f * chestScale, 1.29f}};
  // chest
  std::vector<Vec2> C = {{0.94f * chestScale, 1.29f}, {1.0f * chestScale, 1.36f}, {1.0f * chestScale, 1.42f}, {0.86f * chestScale, 1.47f}, {0.50f, 1.50f}, {0.f, 1.505f}};
  if (c.lod == 2) {
    A = {{0.f, 0.88f}, {0.95f * hipScale, 0.95f}, {waistScale + 0.03f, 1.10f}};
    B = {{waistScale + 0.03f, 1.10f}, {0.94f * chestScale, 1.29f}};
    C = {{0.94f * chestScale, 1.29f}, {1.0f * chestScale, 1.40f}, {0.f, 1.50f}};
  }
  ramp(c, B_PELVIS, B_SPINE, Vec3(0, 0.92f, 0), Vec3(0, 1, 0), 0.16f);
  {
    // below the garment hem the pelvis is covered by the trousers / skirt colour
    float hem = 0.0f;
    switch (S.top) {
      case T_SHIRT: hem = 0.98f; break;
      case T_SUIT: hem = 0.90f; break;
      case T_TSHIRT: hem = 0.97f; break;
      case T_HOODIE: hem = 0.93f; break;
      case T_CHEF: hem = 0.88f; break;
      case T_JACKET: hem = 0.94f; break;
      case T_CARDIGAN: hem = 0.91f; break;
      default: hem = 0.0f; break;
    }
    if (c.lod == 2) hem = 0.0f;
    std::vector<Vec2> lo, hi;
    for (size_t i = 0; i < A.size(); i++) {
      if (A[i].y <= hem) lo.push_back(A[i]);
      if (A[i].y >= hem) hi.push_back(A[i]);
      if (i + 1 < A.size() && (A[i].y < hem) != (A[i + 1].y < hem) && A[i].y != hem && A[i + 1].y != hem) {
        float t = (hem - A[i].y) / (A[i + 1].y - A[i].y);
        Vec2 m(lerpf(A[i].x, A[i + 1].x, t), hem);
        lo.push_back(m);
        hi.push_back(m);
        std::sort(lo.begin(), lo.end(), [](const Vec2& a, const Vec2& b) { return a.y < b.y; });
        std::sort(hi.begin(), hi.end(), [](const Vec2& a, const Vec2& b) { return a.y < b.y; });
      }
    }
    if (hem > 0.f && lo.size() >= 2) {
      st(c, S.botCol, SLOT_CLOTH2, 215, extra);
      aoRamp(c, 0.72f, 1.0f, 0.88f, 1.30f);
      eLathe(mb, rx, rz, Vec3(0, 0, 0), lo, segs);
      st(c, col, slot, 215, extra);
      if (hi.size() >= 2) eLathe(mb, rx, rz, Vec3(0, 0, 0), hi, segs);
    } else {
      eLathe(mb, rx, rz, Vec3(0, 0, 0), A, segs);
    }
  }
  ramp(c, B_SPINE, B_CHEST, Vec3(0, 1.14f, 0), Vec3(0, 1, 0), 0.14f);
  eLathe(mb, rx, rz, Vec3(0, 0, 0), B, segs);
  rigid(c, B_CHEST);
  eLathe(mb, rx, rz, Vec3(0, 0, 0), C, segs);

  if (fem && c.P.detail) {  // bust
    rigid(c, B_CHEST);
    for (int side = -1; side <= 1; side += 2)
      mb.ellipsoid(Vec3(0.058f * (float)side * b, 1.345f, 0.082f * b), Vec3(0.050f, 0.045f, 0.040f), 8, 5);
  }
  aoOff(c);

  // garment details --------------------------------------------------------------------------------------------------
  if (c.P.detail) {
    rigid(c, B_CHEST);
    if (S.top == T_SUIT) {  // shirt front + lapels + tie
      st(c, S.topCol2, SLOT_CLOTH2, 200);
      mb.box(Vec3(0, 1.375f, rz * 0.985f), Vec3(0.036f, 0.095f, 0.006f));
      st(c, S.topCol, SLOT_CLOTH1, 215);
      mb.tri(Vec3(0.012f, 1.46f, rz * 1.0f), Vec3(0.075f, 1.43f, rz * 0.93f), Vec3(0.02f, 1.27f, rz * 1.0f));
      mb.tri(Vec3(-0.012f, 1.46f, rz * 1.0f), Vec3(-0.02f, 1.27f, rz * 1.0f), Vec3(-0.075f, 1.43f, rz * 0.93f));
      if (S.tie) {
        st(c, 0x8A1D2B, SLOT_ACCENT, 160);
        mb.box(Vec3(0, 1.365f, rz * 1.0f + 0.004f), Vec3(0.011f, 0.085f, 0.003f));
        mb.box(Vec3(0, 1.455f, rz * 0.96f), Vec3(0.014f, 0.016f, 0.012f));
      }
    }
    if (S.top == T_CHEF) {  // double breasted buttons
      st(c, 0x9A9A9A, SLOT_ACCENT, 120);
      for (int i = 0; i < 3; i++)
        for (int k = -1; k <= 1; k += 2) mb.box(Vec3(0.045f * (float)k, 1.40f - 0.06f * (float)i, rz * 1.0f + 0.002f), Vec3(0.008f, 0.008f, 0.004f));
    }
    if (S.apron) {
      st(c, 0xE8E8E8, SLOT_CLOTH2, 220);
      rigid(c, B_PELVIS);
      mb.box(Vec3(0, 1.0f, rz * 0.95f + 0.01f), Vec3(0.15f * b, 0.20f, 0.012f));
    }
    if (S.top == T_HOODIE) {  // hood bunched behind the neck + front pocket
      st(c, S.topCol, SLOT_CLOTH1, 230);
      rigid(c, B_CHEST);
      mb.ellipsoid(Vec3(0, 1.505f, -0.055f), Vec3(0.085f * b, 0.055f, 0.06f), 8, 4);
      mb.box(Vec3(0, 1.10f, rz * 1.0f + 0.002f), Vec3(0.095f, 0.045f, 0.006f));
    }
    if (S.top == T_COVERALL || S.top == T_JACKET || S.top == T_CARDIGAN || S.top == T_SHIRT) {  // collar
      st(c, S.top == T_CARDIGAN ? S.topCol2 : S.topCol, S.top == T_CARDIGAN ? SLOT_CLOTH2 : SLOT_CLOTH1, 215, S.camo ? 1 : 0);
      rigid(c, B_NECK);
      mb.cylinder(Vec3(0, 1.455f, 0), 0.045f, 0.064f, 0.058f, c.P.segHead, false, false);
    }
    // belt
    if (S.bottom != BT_SKIRT) {
      st(c, 0x1A1A1A, SLOT_ACCENT, 140);
      rigid(c, B_PELVIS);
      std::vector<Vec2> belt = {{1.0f * hipScale + 0.02f, 0.995f}, {1.0f * hipScale + 0.02f, 1.03f}};
      eLathe(mb, rx, rz, Vec3(0, 0, 0), belt, segs);
      st(c, 0xB0B0B0, SLOT_METAL, 90);
      mb.box(Vec3(0, 1.012f, rz * (1.0f * hipScale + 0.02f) + 0.004f), Vec3(0.016f, 0.014f, 0.004f));
    }
  }

  // neck
  st(c, S.skin, SLOT_SKIN, 170);
  ramp(c, B_NECK, B_HEAD, Vec3(0, 1.50f, 0), Vec3(0, 1, 0), 0.1f);
  mb.cylinder(Vec3(0, 1.47f, 0), 0.14f, 0.050f * b, 0.044f * b, std::max(c.P.segHead - 2, 4), false, false);

  // skirt: rigid at the waist, following the legs towards the hem
  if (S.bottom == BT_SKIRT) {
    st(c, S.botCol, SLOT_CLOTH2, 215);
    aoRamp(c, 0.65f, 1.0f, 0.55f, 1.0f);
    size_t v0 = mb.verts.size();
    std::vector<Vec2> sk = {{1.2f * hipScale, 0.62f}, {1.18f * hipScale, 0.78f}, {1.12f * hipScale, 0.92f}, {1.04f * hipScale, 1.02f}};
    if (c.lod == 2) sk = {{1.2f * hipScale, 0.62f}, {1.04f * hipScale, 1.02f}};
    rigid(c, B_PELVIS);
    eLathe(mb, rx * 1.02f, rz * 1.12f, Vec3(0, 0, 0), sk, segs);
    for (size_t i = v0; i < mb.verts.size(); i++) {
      GVert& g = mb.verts[i];
      float t = saturate((0.98f - g.p.y) / 0.42f);
      float w = t * 0.9f * sstep(0.0f, 0.10f, absf(g.p.x));
      u8 w1 = (u8)(w * 255.f + 0.5f);
      g.bone[0] = B_PELVIS;
      g.bone[1] = g.p.x > 0.f ? B_L_THIGH : B_R_THIGH;
      g.weight[0] = (u8)(255 - w1);
      g.weight[1] = w1;
    }
    aoOff(c);
  }
}

void buildHead(Ctx& c) {
  MeshBuilder& mb = c.mb;
  const HumanoidSpec& S = c.S;
  const LodP& P = c.P;
  const float hy = 1.672f;
  st(c, S.skin, SLOT_SKIN, 165);
  rigid(c, B_HEAD);
  // slightly squarer jaw: head ellipsoid + chin
  mb.ellipsoid(Vec3(0, hy, 0.004f), Vec3(0.083f, 0.105f, 0.097f), P.segHead, P.ringHead);
  if (P.detail) mb.ellipsoid(Vec3(0, hy - 0.055f, 0.024f), Vec3(0.064f, 0.05f, 0.07f), std::max(P.segHead - 2, 5), std::max(P.ringHead - 3, 3));

  if (P.face) {
    // ears
    for (int s = -1; s <= 1; s += 2) mb.ellipsoid(Vec3(0.087f * (float)s, hy - 0.004f, -0.004f), Vec3(0.011f, 0.026f, 0.017f), 6, 4);
    // nose
    mb.taperedBox(Vec3(0, hy - 0.022f, 0.098f), Vec3(0.012f, 0.012f, 0.012f), Vec3(0.007f, 0.02f, 0.008f));
    // eyes, brows, mouth
    st(c, 0x0C0A0A, SLOT_ACCENT, 100);
    for (int s = -1; s <= 1; s += 2) mb.box(Vec3(0.034f * (float)s, hy + 0.012f, 0.088f), Vec3(0.0115f, 0.0065f, 0.005f));
    st(c, S.hair, SLOT_HEAD, 220);
    for (int s = -1; s <= 1; s += 2) mb.box(Vec3(0.034f * (float)s, hy + 0.034f, 0.088f), Vec3(0.016f, 0.0045f, 0.005f));
    st(c, 0x6A2A2A, SLOT_ACCENT, 120);
    mb.box(Vec3(0, hy - 0.058f, 0.088f), Vec3(0.02f, 0.0045f, 0.004f));
    if (S.glasses) {
      st(c, 0x101010, SLOT_ACCENT, 90);
      for (int s = -1; s <= 1; s += 2) {
        mb.box(Vec3(0.036f * (float)s, hy + 0.012f, 0.098f), Vec3(0.021f, 0.0025f, 0.003f));
        mb.box(Vec3(0.036f * (float)s, hy + 0.0f, 0.098f), Vec3(0.021f, 0.0025f, 0.003f));
        mb.box(Vec3(0.057f * (float)s, hy + 0.006f, 0.098f), Vec3(0.0025f, 0.009f, 0.003f));
        mb.box(Vec3(0.015f * (float)s, hy + 0.006f, 0.098f), Vec3(0.0025f, 0.009f, 0.003f));
        mb.box(Vec3(0.087f * (float)s, hy + 0.012f, 0.045f), Vec3(0.0025f, 0.0025f, 0.05f));
      }
    }
  }

  // hair --------------------------------------------------------------------------------------------------------------
  const bool helmet = S.hat == H_HELMET || S.hat == H_HARDHAT;
  if (S.hairStyle != 0 && !(helmet && c.lod >= 1)) {
    st(c, S.hair, SLOT_HEAD, 225);
    int sg = std::max(P.segHead - 1, 5), rg = std::max(P.ringHead - 2, 3);
    mb.ellipsoid(Vec3(0, hy + 0.024f, -0.012f), Vec3(0.092f, 0.092f, 0.106f), sg, rg, 1.0f, 0.12f);
    if (P.detail) {
      mb.ellipsoid(Vec3(0, hy - 0.020f, -0.050f), Vec3(0.082f, 0.066f, 0.052f), sg, rg);  // nape
      if (S.hairStyle == 4) mb.box(Vec3(0.012f, hy + 0.079f, 0.062f), Vec3(0.062f, 0.014f, 0.036f));  // fringe
      if (S.hairStyle == 2) {  // long hair
        mb.box(Vec3(0, hy - 0.10f, -0.082f), Vec3(0.082f, 0.17f, 0.026f));
        for (int s = -1; s <= 1; s += 2) mb.box(Vec3(0.088f * (float)s, hy - 0.04f, -0.03f), Vec3(0.012f, 0.10f, 0.05f));
      }
      if (S.hairStyle == 3) {  // bun
        mb.sphere(Vec3(0, hy + 0.045f, -0.112f), 0.042f, 8, 5);
        st(c, 0x202020, SLOT_ACCENT, 120);
        mb.cylinder(Vec3(0, hy + 0.040f, -0.094f), 0.01f, 0.025f, 0.025f, 8, false, false);
      }
      if (S.hairStyle == 5) mb.box(Vec3(0, hy + 0.07f, 0.06f), Vec3(0.045f, 0.012f, 0.03f));
    }
  }

  // headgear -----------------------------------------------------------------------------------------------------------
  if (S.hat == H_HELMET) {
    u8 ex = S.camo ? 1 : 0;
    st(c, S.hatCol, SLOT_HEAD, 205, ex);
    mb.ellipsoid(Vec3(0, hy + 0.040f, -0.006f), Vec3(0.102f, 0.098f, 0.116f), std::max(P.segHead, 6), std::max(P.ringHead - 1, 3), 1.0f, -0.16f);
    if (P.detail) {
      st(c, 0x1B1B1B, SLOT_ACCENT, 150);
      mb.box(Vec3(0, hy + 0.092f, 0.109f), Vec3(0.02f, 0.020f, 0.012f));  // NVG mount
      mb.box(Vec3(0, hy + 0.058f, 0.1f), Vec3(0.048f, 0.011f, 0.018f));   // goggles strap block
      for (int s = -1; s <= 1; s += 2) mb.box(Vec3(0.098f * (float)s, hy + 0.0f, 0.02f), Vec3(0.004f, 0.045f, 0.012f));  // chin strap
    }
  } else if (S.hat == H_HARDHAT) {
    st(c, S.hatCol, SLOT_HEAD, 120);
    mb.ellipsoid(Vec3(0, hy + 0.047f, 0.0f), Vec3(0.104f, 0.094f, 0.116f), std::max(P.segHead, 6), std::max(P.ringHead - 1, 3), 1.0f, -0.04f);
    if (P.detail) {
      mb.box(Vec3(0, hy + 0.047f, 0.121f), Vec3(0.08f, 0.0055f, 0.052f));  // brim
      mb.box(Vec3(0, hy + 0.142f, -0.005f), Vec3(0.012f, 0.008f, 0.095f));  // ridge
    }
  } else if (S.hat == H_CAP) {
    st(c, S.hatCol, SLOT_HEAD, 210, S.camo ? 1 : 0);
    mb.ellipsoid(Vec3(0, hy + 0.060f, -0.004f), Vec3(0.096f, 0.078f, 0.108f), std::max(P.segHead, 6), std::max(P.ringHead - 2, 3), 1.0f, -0.05f);
    if (P.detail) mb.box(Vec3(0, hy + 0.047f, 0.114f), Vec3(0.066f, 0.0035f, 0.044f));
  } else if (S.hat == H_TOQUE) {
    st(c, S.hatCol, SLOT_HEAD, 230);
    mb.cylinder(Vec3(0, hy + 0.062f, -0.004f), 0.12f, 0.088f, 0.094f, std::max(P.segHead, 6), false, false);
    mb.ellipsoid(Vec3(0, hy + 0.205f, -0.004f), Vec3(0.116f, 0.062f, 0.116f), std::max(P.segHead, 6), std::max(P.ringHead - 2, 3));
  }
}

// ------------------------------------------------------------------------------------------------------------------
// limbs (built for the left side, mirrored afterwards)
void buildArmL(Ctx& c) {
  MeshBuilder& mb = c.mb;
  const HumanoidSpec& S = c.S;
  const LodP& P = c.P;
  const float b = S.build;
  const Vec3 sh = kBindPos[B_L_UPPERARM], el = kBindPos[B_L_FOREARM], wr = kBindPos[B_L_HAND];
  const Vec3 d1 = normalize(el - sh);
  const float r1 = 0.047f * b, r2 = 0.040f * b, r3 = 0.031f * b;
  const bool shortSleeve = S.top == T_TSHIRT;
  const u8 extra = S.camo ? 1 : 0;
  const bool rr = P.caps;
  const int sg = P.segLimb, rg = P.ringLimb;

  // shoulder ball
  if (P.detail) {
    st(c, S.top == T_COVERALL || S.top == T_SUIT || S.top == T_JACKET || S.top == T_CARDIGAN || S.top == T_SHIRT || S.top == T_HOODIE || S.top == T_CHEF ? S.topCol : S.topCol, SLOT_CLOTH1, 215, extra);
    if (shortSleeve) st(c, S.topCol, SLOT_CLOTH1, 215, extra);
    rigid(c, B_L_UPPERARM);
    mb.sphere(sh + Vec3(-0.004f, -0.004f, 0), r1 * 1.12f, std::max(sg, 6), 4);
  }

  // upper arm
  Vec3 ramp0 = el - d1 * 0.07f;
  if (shortSleeve) {
    Vec3 cut = sh + (el - sh) * 0.50f;
    st(c, S.topCol, SLOT_CLOTH1, 215, extra);
    rigid(c, B_L_UPPERARM);
    mb.capsule(sh, cut, r1 + 0.005f, r1 * 0.98f + 0.005f, sg, rg, rr, false);
    st(c, S.skin, SLOT_SKIN, 170);
    ramp(c, B_L_UPPERARM, B_L_FOREARM, ramp0, d1, 0.14f);
    mb.capsule(cut, el, r1 * 0.97f, r2, sg, rg, false, rr);
  } else {
    st(c, S.topCol, SLOT_CLOTH1, 215, extra);
    ramp(c, B_L_UPPERARM, B_L_FOREARM, ramp0, d1, 0.14f);
    mb.capsule(sh, el, r1 + 0.005f, r2 + 0.005f, sg, rg, rr, rr);
  }
  // forearm
  if (shortSleeve) st(c, S.skin, SLOT_SKIN, 170);
  else st(c, S.top == T_CARDIGAN ? S.topCol : S.topCol, SLOT_CLOTH1, 215, extra);
  ramp(c, B_L_UPPERARM, B_L_FOREARM, ramp0, d1, 0.14f);
  // below the elbow ramp the weights reach the forearm after 0.07 m
  mb.capsule(el, wr, (shortSleeve ? r2 : r2 + 0.005f), (shortSleeve ? r3 : r3 + 0.004f), sg, rg, false, rr);
  aoOff(c);

  // hand
  const bool glove = S.gloves;
  st(c, glove ? (S.camo ? 0x1E2118 : 0x2A2A2A) : S.skin, glove ? SLOT_ACCENT : SLOT_SKIN, glove ? 170 : 170);
  rigid(c, B_L_HAND);
  Vec3 hc = wr + Vec3(0.0f, -0.052f, 0.0f);
  mb.ellipsoid(hc, Vec3(0.032f, 0.056f, 0.022f) * (0.95f + 0.05f * b), std::max(sg, 6), std::max(rg + 1, 3));
  if (P.detail) {
    mb.capsule(wr + Vec3(-0.018f, -0.030f, 0.010f), wr + Vec3(-0.016f, -0.076f, 0.028f), 0.0105f, 0.009f, 6, 1, true, true);  // thumb
    if (glove || S.camo) {
      st(c, S.camo ? 0x1E2118 : S.topCol, SLOT_ACCENT, 170);
      mb.cylinder(wr + Vec3(0, 0.012f, 0), 0.05f, 0.035f, 0.036f, 6, false, false);
    }
  }
}

void buildLegL(Ctx& c) {
  MeshBuilder& mb = c.mb;
  const HumanoidSpec& S = c.S;
  const LodP& P = c.P;
  const float b = S.build;
  const Vec3 hip = kBindPos[B_L_THIGH], kn = kBindPos[B_L_SHIN], an = kBindPos[B_L_FOOT];
  const Vec3 d1 = normalize(kn - hip);
  const float r0 = 0.086f * b, r1 = 0.060f * b, r2 = 0.042f * b;
  const int sg = P.segLimb, rg = P.ringLimb;
  const bool rr = P.caps;
  const u8 extra = S.camo ? 1 : 0;
  const bool skirt = S.bottom == BT_SKIRT, shorts = S.bottom == BT_SHORTS;
  const Vec3 ramp0 = kn - d1 * 0.09f;
  aoRamp(c, 0.55f, 1.0f, 0.0f, 0.55f);

  // thigh
  if (skirt) st(c, S.skin, SLOT_SKIN, 150);
  else st(c, S.botCol, SLOT_CLOTH2, 215, extra);
  ramp(c, B_L_THIGH, B_L_SHIN, ramp0, d1, 0.18f);
  mb.capsule(hip + Vec3(0, 0.0f, 0), kn, r0 + (skirt ? 0.f : 0.004f), r1 + (skirt ? 0.f : 0.004f), sg, rg, rr, rr);
  // shin
  if (skirt || shorts) st(c, skirt ? S.skin : S.skin, SLOT_SKIN, 150);
  else st(c, S.botCol, SLOT_CLOTH2, 215, extra);
  ramp(c, B_L_THIGH, B_L_SHIN, ramp0, d1, 0.18f);
  mb.capsule(kn, an + Vec3(0, 0.02f, 0), r1 + (skirt ? 0.f : 0.004f), r2 + (skirt ? 0.f : 0.003f), sg, rg, false, rr);
  aoOff(c);

  // footwear
  const bool boots = S.camo || S.top == T_COVERALL;
  st(c, S.shoe, SLOT_ACCENT, 140);
  rigid(c, B_L_FOOT);
  if (boots) {
    st(c, S.shoe, SLOT_ACCENT, 150);
    rigid(c, B_L_SHIN);
    mb.cylinder(Vec3(an.x, 0.07f, an.z), 0.15f, 0.050f * b, 0.054f * b, std::max(sg - 1, 4), false, true);
    rigid(c, B_L_FOOT);
  }
  if (P.detail) {
    aoRamp(c, 0.5f, 1.0f, 0.0f, 0.1f);
    mb.taperedBox(Vec3(an.x, 0.044f, 0.058f), Vec3(0.044f, 0.044f, 0.118f), Vec3(0.036f, 0.044f, 0.092f));
    aoOff(c);
    st(c, 0x0E0E0E, SLOT_ACCENT, 200);
    mb.box(Vec3(an.x, 0.009f, 0.062f), Vec3(0.046f, 0.009f, 0.122f));
  } else {
    mb.boxMinMax(Vec3(an.x - 0.04f, 0.0f, -0.055f), Vec3(an.x + 0.04f, 0.09f, 0.175f));
  }
}

// ------------------------------------------------------------------------------------------------------------------
// gear
void buildGear(Ctx& c) {
  MeshBuilder& mb = c.mb;
  const HumanoidSpec& S = c.S;
  const float b = S.build;
  const float zf = 0.108f * b, zb = -0.108f * b;
  if (S.vest) {
    st(c, 0x434A35, SLOT_GEAR, 190);
    rigid(c, B_CHEST);
    // plate carrier: front and back plates and a side wrap
    mb.box(Vec3(0, 1.345f, zf + 0.012f), Vec3(0.138f * b, 0.125f, 0.018f));
    mb.box(Vec3(0, 1.345f, zb - 0.012f), Vec3(0.138f * b, 0.125f, 0.018f));
    for (int s = -1; s <= 1; s += 2) mb.box(Vec3(0.098f * (float)s * b, 1.455f, 0.0f), Vec3(0.032f, 0.012f, 0.1f));
    if (c.P.detail) {
      st(c, 0x3A4030, SLOT_GEAR, 200);
      rigid(c, B_SPINE);
      std::vector<Vec2> wrap = {{1.0f, 1.19f}, {1.03f, 1.20f}, {1.03f, 1.27f}, {1.0f, 1.28f}};
      eLathe(mb, 0.168f * b, 0.105f * b, Vec3(0, 0, 0), wrap, c.P.segTorso);
      rigid(c, B_CHEST);
      for (int k = -1; k <= 1; k++) mb.box(Vec3(0.058f * (float)k, 1.265f, zf + 0.04f), Vec3(0.024f, 0.04f, 0.018f));  // magazine pouches
      mb.box(Vec3(-0.115f * b, 1.30f, zf + 0.02f), Vec3(0.03f, 0.05f, 0.022f));
      st(c, 0x1C1C1C, SLOT_ACCENT, 160);
      mb.box(Vec3(0.0f, 1.43f, zf + 0.034f), Vec3(0.045f, 0.012f, 0.012f));
    }
  }
  if (S.hiVis) {
    st(c, 0xC8E21C, SLOT_GEAR, 215);
    rigid(c, B_CHEST);
    mb.box(Vec3(0, 1.36f, zf + 0.006f), Vec3(0.15f * b, 0.12f, 0.010f));
    mb.box(Vec3(0, 1.36f, zb - 0.006f), Vec3(0.15f * b, 0.12f, 0.010f));
    for (int s = -1; s <= 1; s += 2) mb.box(Vec3(0.105f * (float)s * b, 1.46f, 0.0f), Vec3(0.032f, 0.010f, 0.098f));
    if (c.P.detail) {
      st(c, 0xE0E0E0, SLOT_ACCENT, 90, 0, 14);
      mb.box(Vec3(0, 1.30f, zf + 0.0125f), Vec3(0.152f * b, 0.014f, 0.003f));
      mb.box(Vec3(0, 1.30f, zb - 0.0125f), Vec3(0.152f * b, 0.014f, 0.003f));
    }
  }
  if (S.pack == P_ASSAULT) {
    st(c, S.packCol, SLOT_GEAR, 220);
    rigid(c, B_CHEST);
    mb.box(Vec3(0, 1.30f, zb - 0.085f), Vec3(0.12f * b, 0.17f, 0.07f));
    if (c.P.detail) {
      mb.box(Vec3(0, 1.17f, zb - 0.13f), Vec3(0.08f, 0.06f, 0.025f));
      st(c, 0x2A2A24, SLOT_ACCENT, 200);
      for (int s = -1; s <= 1; s += 2) mb.box(Vec3(0.085f * (float)s, 1.40f, zb - 0.02f), Vec3(0.016f, 0.012f, 0.05f));
    }
  } else if (S.pack == P_DELIVERY) {
    st(c, S.packCol, SLOT_GEAR, 200);
    rigid(c, B_CHEST);
    mb.box(Vec3(0, 1.36f, zb - 0.20f), Vec3(0.21f, 0.21f, 0.20f));
    if (c.P.detail) {
      st(c, 0xF4F4F4, SLOT_ACCENT, 180);
      mb.box(Vec3(0, 1.36f, zb - 0.402f), Vec3(0.15f, 0.045f, 0.004f));
      mb.box(Vec3(0, 1.36f, zb - 0.0f), Vec3(0.2f, 0.2f, 0.005f)); // (hidden against the back)
      st(c, 0x1A1A1A, SLOT_ACCENT, 200);
      for (int s = -1; s <= 1; s += 2) mb.box(Vec3(0.085f * (float)s, 1.42f, zb - 0.0f), Vec3(0.014f, 0.016f, 0.07f));
    }
  }
  if (S.armband && c.P.detail) {
    const Vec3 sh = kBindPos[B_L_UPPERARM], el = kBindPos[B_L_FOREARM];
    st(c, 0xC4151F, SLOT_ACCENT, 190);
    rigid(c, B_L_UPPERARM);
    mb.capsule(sh + (el - sh) * 0.36f, sh + (el - sh) * 0.60f, 0.0645f * b, 0.0635f * b, c.P.segLimb, 1, false, false);
    st(c, 0xF2F2F2, SLOT_ACCENT, 190);
    mb.box(sh + (el - sh) * 0.48f + Vec3(0.058f * b, 0, 0), Vec3(0.004f, 0.022f, 0.022f));
  }
}

// ------------------------------------------------------------------------------------------------------------------
// weapons (weapon local space, offset to the weapon bone's bind position)
void buildWeapon(Ctx& c, WeaponType w) {
  if (w == W_NONE) return;
  MeshBuilder& mb = c.mb;
  const int lod = c.lod;
  mb.pushTRS(kBindPos[B_WEAPON]);
  rigid(c, B_WEAPON);
  const int cs = lod == 0 ? 8 : 6;
  const u32 polymer = 0x1B1C1E, steel = 0x4A4C50, wood = 0x6A4528;
  switch (w) {
    case W_RIFLE: {
      st(c, polymer, SLOT_ACCENT, 130);
      mb.box(Vec3(0, 0.072f, 0.085f), Vec3(0.021f, 0.034f, 0.17f));
      mb.box(Vec3(0, 0.045f, -0.20f), Vec3(0.017f, 0.040f, 0.105f));
      mb.box(Vec3(0, -0.025f, 0.115f), Vec3(0.0125f, 0.075f, 0.022f));
      mb.box(Vec3(0, 0.07f, 0.375f), Vec3(0.026f, 0.027f, 0.125f));
      st(c, steel, SLOT_METAL, 90);
      zcyl(mb, 0, 0.075f, 0.49f, 0.62f, 0.0085f, 0.0085f, cs);
      if (lod < 2) {
        zcyl(mb, 0, 0.075f, 0.62f, 0.665f, 0.012f, 0.012f, cs);
        mb.box(Vec3(0, 0.113f, 0.01f), Vec3(0.008f, 0.01f, 0.01f));
      }
      if (lod == 0) {
        st(c, polymer, SLOT_ACCENT, 130);
        mb.box(Vec3(0, -0.04f, -0.025f), Vec3(0.014f, 0.05f, 0.019f));
        mb.box(Vec3(0, 0.03f, -0.31f), Vec3(0.018f, 0.05f, 0.008f));
        mb.box(Vec3(0, 0.012f, 0.045f), Vec3(0.004f, 0.012f, 0.035f));
        st(c, steel, SLOT_METAL, 90);
        mb.box(Vec3(0, 0.108f, 0.2f), Vec3(0.01f, 0.004f, 0.15f));
        mb.box(Vec3(0, 0.105f, 0.58f), Vec3(0.003f, 0.015f, 0.003f));
      }
      break;
    }
    case W_LMG: {
      st(c, polymer, SLOT_ACCENT, 130);
      mb.box(Vec3(0, 0.075f, 0.07f), Vec3(0.03f, 0.04f, 0.22f));
      mb.box(Vec3(0, 0.04f, -0.22f), Vec3(0.02f, 0.05f, 0.11f));
      mb.box(Vec3(0, -0.015f, 0.07f), Vec3(0.046f, 0.052f, 0.075f));
      st(c, steel, SLOT_METAL, 90);
      mb.box(Vec3(0, 0.085f, 0.44f), Vec3(0.022f, 0.022f, 0.12f));
      zcyl(mb, 0, 0.08f, 0.56f, 0.78f, 0.011f, 0.011f, cs);
      if (lod < 2) zcyl(mb, 0, 0.08f, 0.78f, 0.82f, 0.015f, 0.015f, cs);
      if (lod == 0) {
        mb.box(Vec3(0, 0.13f, 0.28f), Vec3(0.006f, 0.012f, 0.06f));
        for (int s = -1; s <= 1; s += 2) mb.box(Vec3(0.032f * (float)s, 0.04f, 0.56f), Vec3(0.003f, 0.003f, 0.11f));
        st(c, polymer, SLOT_ACCENT, 130);
        mb.box(Vec3(0, -0.04f, -0.03f), Vec3(0.014f, 0.05f, 0.019f));
      }
      break;
    }
    case W_SHOTGUN: {
      st(c, steel, SLOT_METAL, 90);
      mb.box(Vec3(0, 0.055f, 0.05f), Vec3(0.022f, 0.036f, 0.13f));
      zcyl(mb, 0, 0.065f, 0.18f, 0.70f, 0.0125f, 0.0125f, cs);
      if (lod < 2) zcyl(mb, 0, 0.032f, 0.18f, 0.60f, 0.011f, 0.011f, cs);
      st(c, wood, SLOT_ACCENT, 140);
      mb.box(Vec3(0, 0.03f, 0.36f), Vec3(0.03f, 0.026f, 0.09f));
      mb.box(Vec3(0, 0.03f, -0.20f), Vec3(0.02f, 0.05f, 0.12f));
      if (lod == 0) {
        mb.box(Vec3(0, -0.03f, -0.04f), Vec3(0.015f, 0.045f, 0.02f));
        mb.box(Vec3(0, 0.02f, -0.32f), Vec3(0.019f, 0.052f, 0.01f));
        st(c, steel, SLOT_METAL, 90);
        mb.box(Vec3(0, 0.082f, 0.69f), Vec3(0.003f, 0.006f, 0.003f));
      }
      break;
    }
    case W_HUNTING: {
      st(c, wood, SLOT_ACCENT, 130);
      mb.box(Vec3(0, 0.03f, -0.17f), Vec3(0.02f, 0.055f, 0.17f));
      mb.box(Vec3(0, 0.035f, 0.30f), Vec3(0.02f, 0.02f, 0.18f));
      st(c, steel, SLOT_METAL, 90);
      mb.box(Vec3(0, 0.065f, 0.10f), Vec3(0.016f, 0.026f, 0.10f));
      zcyl(mb, 0, 0.065f, 0.20f, 0.74f, 0.0105f, 0.0095f, cs);
      st(c, 0x1A1B1D, SLOT_METAL, 70);
      zcyl(mb, 0, 0.122f, -0.03f, 0.30f, 0.016f, 0.016f, cs);
      if (lod < 2) zcyl(mb, 0, 0.122f, 0.30f, 0.37f, 0.016f, 0.024f, cs);
      if (lod == 0) {
        zcyl(mb, 0, 0.122f, -0.07f, -0.03f, 0.021f, 0.016f, cs);
        st(c, steel, SLOT_METAL, 90);
        mb.box(Vec3(0, 0.097f, 0.02f), Vec3(0.006f, 0.014f, 0.008f));
        mb.box(Vec3(0, 0.097f, 0.22f), Vec3(0.006f, 0.014f, 0.008f));
        mb.box(Vec3(0.036f, 0.07f, -0.005f), Vec3(0.02f, 0.005f, 0.005f));
        mb.sphere(Vec3(0.058f, 0.07f, -0.005f), 0.009f, 6, 4);
      }
      break;
    }
    case W_PISTOL: {
      st(c, steel, SLOT_METAL, 80);
      mb.box(Vec3(0, 0.052f, 0.075f), Vec3(0.013f, 0.021f, 0.105f));
      st(c, polymer, SLOT_ACCENT, 130);
      mb.box(Vec3(0, 0.0f, 0.0f), Vec3(0.014f, 0.055f, 0.025f));
      if (lod == 0) {
        mb.box(Vec3(0, 0.02f, 0.06f), Vec3(0.012f, 0.012f, 0.035f));
        mb.box(Vec3(0, 0.008f, 0.058f), Vec3(0.003f, 0.012f, 0.025f));
      }
      break;
    }
    default: break;
  }
  mb.pop();
}

}  // namespace

static const HumanoidSpec& humanoidSpec(u32 id) { return kSpecs[id < MODEL_HUMANOID_END ? id : 0]; }
const char* humanoidName(u32 id) { return humanoidSpec(id).name; }
WeaponType humanoidWeapon(u32 id) { return humanoidSpec(id).weapon; }

void buildHumanoidLod(u32 modelId, int lod, SkinMeshData* out) {
  const HumanoidSpec& S = humanoidSpec(modelId);
  lod = clampi(lod, 0, 2);
  MeshBuilder mb;
  Ctx c{mb, S, kLod[lod], lod};

  buildTorso(c);
  buildHead(c);
  buildGear(c);

  // left side parts, mirrored to the right
  size_t v0 = mb.verts.size(), i0 = mb.idx.size();
  buildArmL(c);
  buildLegL(c);
  u8 map[B_COUNT];
  for (int i = 0; i < B_COUNT; i++) map[i] = (u8)i;
  map[B_L_UPPERARM] = B_R_UPPERARM; map[B_R_UPPERARM] = B_L_UPPERARM;
  map[B_L_FOREARM] = B_R_FOREARM;   map[B_R_FOREARM] = B_L_FOREARM;
  map[B_L_HAND] = B_R_HAND;         map[B_R_HAND] = B_L_HAND;
  map[B_L_THIGH] = B_R_THIGH;       map[B_R_THIGH] = B_L_THIGH;
  map[B_L_SHIN] = B_R_SHIN;         map[B_R_SHIN] = B_L_SHIN;
  map[B_L_FOOT] = B_R_FOOT;         map[B_R_FOOT] = B_L_FOOT;
  mb.mirrorX(v0, i0, map);

  // armband is one sided (left upper arm) and is emitted by buildGear; weapon last
  buildWeapon(c, S.weapon);
  mb.appendToSkin(*out);
}

}  // namespace ob
