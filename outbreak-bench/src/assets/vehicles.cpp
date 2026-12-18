// Outbreak Bench - procedural vehicles (military and civilian) and props.
// Conventions: +Z is forward, +Y up, the origin is the ground contact point below the centre of the vehicle.
#include <algorithm>
#include <cmath>
#include <vector>

#include "assets/mesh_builder.h"
#include "assets/models.h"

namespace ob {
namespace {

void vst(MeshBuilder& mb, u32 hex, u8 slot, u8 rough = 190, u8 extra = 0, u8 emis = 0) {
  Style& s = mb.style;
  s.color = hexColor(hex);
  s.slot = slot;
  s.rough = rough;
  s.extra = extra;
  s.emis = emis;
  s.mat = MAT_SOLID;
}
void vbone(MeshBuilder& mb, int b) {
  mb.style.bone0 = (u8)b;
  mb.style.bone1 = (u8)b;
  mb.style.ramp = false;
}
void vao(MeshBuilder& mb, float bottom, float top, float y0, float y1) {
  Style& s = mb.style;
  s.aoBottom = bottom;
  s.aoTop = top;
  s.aoY0 = y0;
  s.aoY1 = y1;
}
void vaoOff(MeshBuilder& mb) { mb.style.aoBottom = mb.style.aoTop = 1.f; }

// convex (z,y) side profile extruded along X
void sideProfile(MeshBuilder& mb, const std::vector<Vec2>& zy, float x0, float x1) {
  std::vector<Vec2> fp;
  for (const Vec2& p : zy) fp.push_back(Vec2(-p.y, p.x));
  mb.push(mat34FromQTS(qZ(-kHalfPi), Vec3(0, 0, 0), 1.f));
  mb.prism(fp, x0, x1, true, true);
  mb.pop();
}
// convex (x,y) cross section extruded along Z
void crossSection(MeshBuilder& mb, const std::vector<Vec2>& xy, float z0, float z1) {
  std::vector<Vec2> fp;
  for (const Vec2& p : xy) fp.push_back(Vec2(p.x, -p.y));
  mb.push(mat34FromQTS(qX(kHalfPi), Vec3(0, 0, 0), 1.f));
  mb.prism(fp, z0, z1, true, true);
  mb.pop();
}
// cylinder along +Z
void zcyl(MeshBuilder& mb, float x, float y, float z0, float z1, float r0, float r1, int segs, bool c0 = true, bool c1 = true) {
  mb.push(mat34FromQTS(qX(kHalfPi), Vec3(x, y, z0), 1.f));
  mb.cylinder(Vec3(0, 0, 0), z1 - z0, r0, r1, segs, c0, c1);
  mb.pop();
}
// cylinder along X (wheels)
void xcyl(MeshBuilder& mb, float x0, float y, float z, float width, float r0, float r1, int segs, bool c0 = true, bool c1 = true) {
  mb.push(mat34FromQTS(qZ(-kHalfPi), Vec3(x0, y, z), 1.f));
  mb.cylinder(Vec3(0, 0, 0), width, r0, r1, segs, c0, c1);
  mb.pop();
}
void wheel(MeshBuilder& mb, float x, float y, float z, float r, float w, int segs, int lod, bool outward) {
  float x0 = outward ? x : x - w;
  vst(mb, 0x151515, SLOT_GEAR, 235);
  xcyl(mb, x0, y, z, w, r, r, segs, true, true);
  if (lod == 0) {
    vst(mb, 0x8A8D90, SLOT_METAL, 110);
    float xe = outward ? x + w + 0.004f : x - w - 0.004f;
    xcyl(mb, xe - 0.004f, y, z, 0.008f, r * 0.58f, r * 0.58f, segs, true, true);
  }
}

// ------------------------------------------------------------------------------------------------------------------
void buildTank(MeshBuilder& mb, int lod, VehicleSpec* sp) {
  const u8 camo = 2;
  const int cs = lod == 0 ? 12 : (lod == 1 ? 8 : 6);
  vao(mb, 0.45f, 1.0f, 0.0f, 1.4f);
  // hull
  vst(mb, 0x4A5236, SLOT_CLOTH1, 200, camo);
  vbone(mb, 0);
  sideProfile(mb, {{3.45f, 0.55f}, {3.45f, 0.85f}, {2.55f, 1.38f}, {-3.3f, 1.38f}, {-3.5f, 0.95f}, {-3.5f, 0.55f}}, -1.25f, 1.25f);
  // side skirts
  for (int s = -1; s <= 1; s += 2) {
    mb.box(Vec3(1.62f * (float)s, 0.86f, -0.2f), Vec3(0.07f, 0.32f, 2.9f));
  }
  // tracks
  vst(mb, 0x23231F, SLOT_GEAR, 240);
  for (int s = -1; s <= 1; s += 2) {
    float x0 = s > 0 ? 1.25f : -1.85f, x1 = s > 0 ? 1.85f : -1.25f;
    sideProfile(mb, {{3.2f, 0.0f}, {3.55f, 0.35f}, {3.3f, 0.92f}, {-3.3f, 0.92f}, {-3.55f, 0.35f}, {-3.2f, 0.0f}}, x0, x1);
  }
  if (lod == 0) {
    vst(mb, 0x3A3C3A, SLOT_METAL, 150);
    for (int s = -1; s <= 1; s += 2)
      for (int i = 0; i < 6; i++) xcyl(mb, s > 0 ? 1.85f : -1.86f, 0.40f, 2.55f - (float)i * 1.0f, 0.012f, 0.34f, 0.34f, 12, true, true);
    vst(mb, 0x23231F, SLOT_GEAR, 240);
    for (int s = -1; s <= 1; s += 2) mb.box(Vec3(1.55f * (float)s, 0.98f, 3.15f), Vec3(0.3f, 0.04f, 0.4f));
  }
  // rear deck details
  vst(mb, 0x2B2E26, SLOT_ACCENT, 220);
  mb.box(Vec3(0, 1.4f, -2.6f), Vec3(0.95f, 0.03f, 0.7f));
  if (lod < 2) {
    vst(mb, 0xE6E0C0, SLOT_EMISSIVE, 120, 0, 200);
    for (int s = -1; s <= 1; s += 2) mb.box(Vec3(0.95f * (float)s, 0.95f, 3.45f), Vec3(0.12f, 0.06f, 0.02f));
  }

  // turret (bone 1)
  vst(mb, 0x4A5236, SLOT_CLOTH1, 200, camo);
  vbone(mb, 1);
  mb.prism({{-0.95f, 1.65f}, {0.95f, 1.65f}, {1.5f, 0.75f}, {1.5f, -1.55f}, {1.15f, -1.95f}, {-1.15f, -1.95f}, {-1.5f, -1.55f}, {-1.5f, 0.75f}}, 1.38f, 1.98f, true, false);
  mb.prism({{-0.7f, 1.2f}, {0.7f, 1.2f}, {1.25f, 0.5f}, {1.25f, -1.6f}, {-1.25f, -1.6f}, {-1.25f, 0.5f}}, 1.98f, 2.16f, true, false);
  if (lod < 2) {
    vst(mb, 0x2B2E26, SLOT_ACCENT, 200);
    mb.cylinder(Vec3(-0.6f, 2.16f, -0.75f), 0.2f, 0.32f, 0.3f, cs, false, true);       // commander cupola
    zcyl(mb, -0.6f, 2.42f, -0.65f, 0.35f, 0.022f, 0.022f, 6);                           // MG
    mb.box(Vec3(0.58f, 2.27f, 0.45f), Vec3(0.22f, 0.11f, 0.2f));                       // gunner sight
    vst(mb, 0x9FD0C0, SLOT_EMISSIVE, 80, 0, 120);
    mb.box(Vec3(0.58f, 2.28f, 0.66f), Vec3(0.12f, 0.06f, 0.008f));
    vst(mb, 0x2B2E26, SLOT_METAL, 120);
    mb.cylinder(Vec3(0.95f, 2.16f, -1.5f), 1.4f, 0.012f, 0.008f, 4, false, false);     // antenna
    if (lod == 0) {  // smoke dischargers on both turret sides
      vst(mb, 0x2B2E26, SLOT_METAL, 150);
      for (int s = -1; s <= 1; s += 2)
        for (int i = 0; i < 3; i++) xcyl(mb, s > 0 ? 1.5f : -1.64f, 1.9f, 0.1f + 0.14f * (float)i, 0.14f, 0.05f, 0.05f, 6, true, true);
    }
  }
  // gun mantlet (bone 2) and barrel (bone 3)
  vst(mb, 0x4A5236, SLOT_CLOTH1, 200, camo);
  vbone(mb, 2);
  mb.box(Vec3(0, 1.74f, 1.68f), Vec3(0.55f, 0.27f, 0.17f));
  vst(mb, 0x2C2E2C, SLOT_METAL, 110);
  vbone(mb, 3);
  zcyl(mb, 0, 1.74f, 1.8f, 6.2f, 0.066f, 0.062f, cs, false, true);
  if (lod < 2) zcyl(mb, 0, 1.74f, 3.3f, 4.3f, 0.095f, 0.095f, cs);
  vaoOff(mb);
  if (sp) {
    sp->muzzle = Vec3(0, 1.74f, 6.25f);
    sp->turretPivot = Vec3(0, 1.38f, -0.2f);
    sp->gunPivot = Vec3(0, 1.74f, 1.6f);
    sp->lightPos = Vec3(0, 0.95f, 3.5f);
    sp->length = 7.1f;
    sp->width = 3.7f;
    sp->height = 2.4f;
  }
}

// ------------------------------------------------------------------------------------------------------------------
void buildApc(MeshBuilder& mb, int lod, VehicleSpec* sp) {
  const u8 camo = 2;
  const int cs = lod == 0 ? 14 : (lod == 1 ? 10 : 6);
  vao(mb, 0.45f, 1.0f, 0.0f, 1.6f);
  vst(mb, 0x4B5438, SLOT_CLOTH1, 200, camo);
  vbone(mb, 0);
  sideProfile(mb, {{3.4f, 0.62f}, {3.4f, 1.12f}, {2.75f, 1.78f}, {-3.4f, 1.95f}, {-3.4f, 0.7f}}, -1.2f, 1.2f);
  // fender / wheel wells
  vst(mb, 0x23251F, SLOT_ACCENT, 230);
  for (int s = -1; s <= 1; s += 2) mb.box(Vec3(1.22f * (float)s, 0.86f, 0.0f), Vec3(0.045f, 0.22f, 3.0f));
  // wheels (4 axles)
  const float zs[4] = {2.45f, 1.3f, -1.15f, -2.3f};
  for (int s = -1; s <= 1; s += 2)
    for (int i = 0; i < 4; i++) wheel(mb, 1.12f * (float)s + (s > 0 ? 0.0f : 0.0f), 0.52f, zs[i], 0.52f, 0.30f, cs, lod, s > 0);
  vst(mb, 0x4B5438, SLOT_CLOTH1, 200, camo);
  // glass + details
  if (lod < 2) {
    vst(mb, 0x1A242C, SLOT_ACCENT, 60);
    mb.quad(Vec3(-0.85f, 1.15f, 3.405f), Vec3(0.85f, 1.15f, 3.405f), Vec3(0.55f, 1.6f, 2.95f), Vec3(-0.55f, 1.6f, 2.95f));  // front windows (approx.)
    for (int s = -1; s <= 1; s += 2) mb.box(Vec3(1.205f * (float)s, 1.42f, 2.2f), Vec3(0.012f, 0.17f, 0.32f));
    vst(mb, 0xE6E0C0, SLOT_EMISSIVE, 120, 0, 200);
    for (int s = -1; s <= 1; s += 2) mb.box(Vec3(0.95f * (float)s, 0.85f, 3.405f), Vec3(0.14f, 0.07f, 0.01f));
    vst(mb, 0x2B2E26, SLOT_ACCENT, 200);
    mb.box(Vec3(0, 1.97f, -1.2f), Vec3(0.8f, 0.04f, 1.2f));
  }
  // remote weapon station
  vst(mb, 0x4B5438, SLOT_CLOTH1, 200, camo);
  vbone(mb, 1);
  mb.box(Vec3(0, 2.22f, 0.35f), Vec3(0.52f, 0.17f, 0.55f));
  vst(mb, 0x2B2E26, SLOT_ACCENT, 200);
  mb.box(Vec3(0, 2.42f, 0.3f), Vec3(0.28f, 0.06f, 0.3f));
  vbone(mb, 2);
  vst(mb, 0x2C2E2C, SLOT_METAL, 110);
  zcyl(mb, 0.0f, 2.30f, 0.75f, 2.25f, 0.035f, 0.032f, 6, false, true);
  mb.box(Vec3(0.3f, 2.25f, 0.55f), Vec3(0.08f, 0.1f, 0.14f));
  vaoOff(mb);
  if (sp) {
    sp->muzzle = Vec3(0, 2.30f, 2.28f);
    sp->turretPivot = Vec3(0, 2.0f, 0.35f);
    sp->gunPivot = Vec3(0, 2.30f, 0.6f);
    sp->lightPos = Vec3(0, 0.9f, 3.4f);
    sp->length = 6.8f;
    sp->width = 2.5f;
    sp->height = 2.5f;
  }
}

// ------------------------------------------------------------------------------------------------------------------
void buildTruck(MeshBuilder& mb, int lod, VehicleSpec* sp) {
  const u8 camo = 2;
  const int cs = lod == 0 ? 12 : 8;
  vao(mb, 0.4f, 1.0f, 0.0f, 1.8f);
  vbone(mb, 0);
  // chassis
  vst(mb, 0x2B2D28, SLOT_ACCENT, 230);
  mb.box(Vec3(0, 0.78f, -0.1f), Vec3(0.85f, 0.18f, 3.0f));
  // cab + hood
  vst(mb, 0x4B5438, SLOT_CLOTH1, 200, camo);
  sideProfile(mb, {{3.2f, 0.85f}, {3.2f, 1.45f}, {2.5f, 1.55f}, {2.1f, 2.55f}, {1.0f, 2.6f}, {1.0f, 0.85f}}, -1.05f, 1.05f);
  // cargo bed
  mb.box(Vec3(0, 1.05f, -1.9f), Vec3(1.1f, 0.12f, 2.1f));
  for (int s = -1; s <= 1; s += 2) mb.box(Vec3(1.07f * (float)s, 1.42f, -1.9f), Vec3(0.04f, 0.28f, 2.1f));
  mb.box(Vec3(0, 1.42f, -3.97f), Vec3(1.1f, 0.28f, 0.04f));
  // canvas arch
  vst(mb, 0x59603F, SLOT_CLOTH2, 235, camo);
  std::vector<Vec2> arch;
  for (int i = 0; i <= 8; i++) {
    float a = kPi * (float)i / 8.f;
    arch.push_back(Vec2(1.08f * fcos(a), 1.62f + 0.95f * fsin(a)));
  }
  crossSection(mb, arch, -3.95f, -0.2f);
  if (lod < 2) {
    vst(mb, 0x1A242C, SLOT_ACCENT, 60);
    mb.quad(Vec3(-0.9f, 1.75f, 2.505f), Vec3(0.9f, 1.75f, 2.505f), Vec3(0.88f, 2.35f, 2.17f), Vec3(-0.88f, 2.35f, 2.17f));
    for (int s = -1; s <= 1; s += 2) mb.box(Vec3(1.052f * (float)s, 2.0f, 1.55f), Vec3(0.008f, 0.32f, 0.5f));
    vst(mb, 0xE6E0C0, SLOT_EMISSIVE, 120, 0, 200);
    for (int s = -1; s <= 1; s += 2) mb.box(Vec3(0.75f * (float)s, 1.15f, 3.205f), Vec3(0.13f, 0.09f, 0.01f));
    vst(mb, 0x1D1D1B, SLOT_ACCENT, 200);
    mb.box(Vec3(0, 0.65f, 3.2f), Vec3(1.0f, 0.1f, 0.06f));  // bumper
    mb.box(Vec3(0, 0.9f, 3.215f), Vec3(0.55f, 0.18f, 0.01f));  // grille
  }
  // wheels: front axle, rear tandem
  const float zw[3] = {2.2f, -1.4f, -2.7f};
  for (int s = -1; s <= 1; s += 2)
    for (int i = 0; i < 3; i++) wheel(mb, 0.98f * (float)s, 0.55f, zw[i], 0.55f, 0.28f, cs, lod, s > 0);
  vaoOff(mb);
  if (sp) {
    sp->lightPos = Vec3(0, 1.15f, 3.2f);
    sp->length = 7.0f;
    sp->width = 2.3f;
    sp->height = 2.75f;
  }
}

// ------------------------------------------------------------------------------------------------------------------
void buildHeli(MeshBuilder& mb, int lod, VehicleSpec* sp) {
  const int cs = lod == 0 ? 12 : (lod == 1 ? 8 : 6);
  const int rg = lod == 0 ? 7 : 4;
  vao(mb, 0.6f, 1.0f, 0.0f, 2.0f);
  vbone(mb, 0);
  vst(mb, 0x3C443B, SLOT_CLOTH1, 150);
  mb.ellipsoid(Vec3(0, 2.0f, 0.5f), Vec3(1.18f, 1.22f, 2.5f), cs, rg);                 // main cabin
  mb.ellipsoid(Vec3(0, 1.85f, 2.6f), Vec3(0.98f, 0.95f, 1.35f), cs, rg);               // nose
  mb.ellipsoid(Vec3(0, 3.1f, 0.1f), Vec3(0.95f, 0.5f, 1.7f), cs, std::max(rg - 2, 3));  // engine cowling
  // tail boom
  zcyl(mb, 0, 2.55f, -7.0f, -1.5f, 0.2f, 0.55f, cs, true, false);
  vst(mb, 0x3C443B, SLOT_CLOTH2, 150);
  mb.box(Vec3(0, 3.3f, -6.75f), Vec3(0.045f, 0.95f, 0.55f));    // vertical fin
  mb.box(Vec3(0, 2.62f, -6.4f), Vec3(1.15f, 0.035f, 0.36f));    // stabiliser
  // windows
  vst(mb, 0x121A20, SLOT_ACCENT, 50);
  mb.ellipsoid(Vec3(0, 2.2f, 3.0f), Vec3(0.86f, 0.55f, 0.95f), cs, std::max(rg - 2, 3), 1.0f, 0.1f);
  if (lod < 2)
    for (int s = -1; s <= 1; s += 2) {
      mb.box(Vec3(1.17f * (float)s, 2.25f, 1.2f), Vec3(0.02f, 0.38f, 0.65f));
      mb.box(Vec3(1.17f * (float)s, 2.25f, 0.2f), Vec3(0.02f, 0.38f, 0.4f));
    }
  // skids
  vst(mb, 0x1E1F1E, SLOT_METAL, 150);
  for (int s = -1; s <= 1; s += 2) {
    zcyl(mb, 1.25f * (float)s, 0.32f, -2.0f, 3.0f, 0.06f, 0.06f, 6);
    for (int z = 0; z < 2; z++) {
      float zz = z == 0 ? 1.3f : -0.7f;
      mb.capsule(Vec3(1.25f * (float)s, 0.32f, zz), Vec3(0.95f * (float)s, 1.02f, zz), 0.04f, 0.04f, 6, 1, false, false);
    }
  }
  // searchlight + nav lights
  if (lod < 2) {
    vst(mb, 0x2A2D2A, SLOT_METAL, 100);
    mb.cylinder(Vec3(0, 0.78f, 2.9f), 0.3f, 0.26f, 0.26f, cs, false, true);
    vst(mb, 0xFFF3D0, SLOT_EMISSIVE, 60, 0, 255);
    mb.disc(Vec3(0, 0.775f, 2.9f), 0.22f, cs, false);
    vst(mb, 0xFF2020, SLOT_EMISSIVE, 60, 0, 255);
    mb.sphere(Vec3(-1.22f, 2.4f, 0.6f), 0.07f, 5, 3);
    mb.sphere(Vec3(0, 3.55f, -6.9f), 0.08f, 5, 3);
    vst(mb, 0x20FF40, SLOT_EMISSIVE, 60, 0, 255);
    mb.sphere(Vec3(1.22f, 2.4f, 0.6f), 0.07f, 5, 3);
  }
  // main rotor (bone 1): mast, hub, four blades
  vst(mb, 0x2A2D2A, SLOT_METAL, 100);
  vbone(mb, 0);
  mb.cylinder(Vec3(0, 3.5f, 0.1f), 0.55f, 0.14f, 0.1f, 8, false, true);
  vbone(mb, 1);
  mb.cylinder(Vec3(0, 4.0f, 0.1f), 0.18f, 0.3f, 0.3f, cs, true, true);
  for (int i = 0; i < 4; i++) {
    mb.push(mat34FromQTS(qY(kHalfPi * (float)i) * qX(-0.05f), Vec3(0, 4.12f, 0.1f), 1.f));
    vst(mb, 0x1A1C1A, SLOT_ACCENT, 140);
    mb.box(Vec3(0, 0, 4.4f), Vec3(0.17f, 0.018f, 3.9f));
    vst(mb, 0xD0C020, SLOT_ACCENT, 140);
    mb.box(Vec3(0, 0.002f, 8.05f), Vec3(0.172f, 0.019f, 0.32f));
    mb.pop();
  }
  // tail rotor (bone 2): spins about X
  vbone(mb, 2);
  vst(mb, 0x1A1C1A, SLOT_ACCENT, 140);
  mb.push(mat34FromQTS(Quat(), Vec3(0.3f, 3.35f, -6.85f), 1.f));
  xcyl(mb, -0.04f, 0, 0, 0.1f, 0.1f, 0.1f, 6);
  for (int i = 0; i < 4; i++) {
    mb.push(mat34FromQTS(qX(kHalfPi * (float)i), Vec3(0, 0, 0), 1.f));
    mb.box(Vec3(0.02f, 0.0f, 0.92f), Vec3(0.012f, 0.07f, 0.84f));
    mb.pop();
  }
  mb.pop();
  vaoOff(mb);
  if (sp) {
    sp->lightPos = Vec3(0, 0.75f, 2.9f);
    sp->turretPivot = Vec3(0, 4.0f, 0.1f);
    sp->gunPivot = Vec3(0.3f, 3.35f, -6.85f);
    sp->length = 15.3f;
    sp->width = 2.5f;
    sp->height = 5.0f;
  }
}

// ------------------------------------------------------------------------------------------------------------------
struct CarSpec {
  float L, W;       // length, width
  float clearance;  // underbody height
  float belt;       // beltline height
  float roof;       // roof height
  float cowl, trunk;  // z of the windshield base / rear window base
  float roofFront, roofRear;
  float wheelR, wheelW, wheelZf, wheelZr;
  u32 paint, paint2;
  bool twoTone;
  bool taxi, police;
};

void buildCar(MeshBuilder& mb, int lod, const CarSpec& c) {
  const int cs = lod == 0 ? 12 : 8;
  const float hw = c.W * 0.5f;
  vbone(mb, 0);
  vao(mb, 0.45f, 1.0f, 0.0f, 0.9f);
  // lower body
  vst(mb, c.twoTone ? c.paint2 : c.paint, SLOT_CLOTH1 + (c.twoTone ? 1 : 0), 120);
  sideProfile(mb, {{c.L * 0.5f, c.clearance + 0.12f}, {c.L * 0.5f, c.belt - 0.14f}, {c.cowl, c.belt}, {c.trunk, c.belt}, {-c.L * 0.5f, c.belt - 0.06f}, {-c.L * 0.5f, c.clearance + 0.12f}, {c.L * 0.3f, c.clearance}}, -hw, hw);
  if (c.twoTone) {  // white upper panels (hood, roof, trunk lid) on police cars
    vst(mb, c.paint, SLOT_CLOTH1, 120);
    sideProfile(mb, {{c.L * 0.5f, c.belt - 0.14f}, {c.cowl, c.belt + 0.004f}, {c.trunk, c.belt + 0.004f}, {-c.L * 0.5f, c.belt - 0.06f}, {-c.L * 0.5f, c.belt - 0.2f}, {c.L * 0.5f, c.belt - 0.28f}}, -hw - 0.004f, hw + 0.004f);
  }
  // greenhouse: glass body + roof slab + pillars
  vst(mb, 0x0E161C, SLOT_ACCENT, 40);
  sideProfile(mb, {{c.cowl, c.belt}, {c.roofFront, c.roof - 0.04f}, {c.roofRear, c.roof - 0.04f}, {c.trunk, c.belt}}, -hw * 0.9f, hw * 0.9f);
  vst(mb, c.paint, SLOT_CLOTH1, 120);
  sideProfile(mb, {{c.roofFront + 0.02f, c.roof - 0.05f}, {c.roofFront + 0.06f, c.roof}, {c.roofRear - 0.06f, c.roof}, {c.roofRear - 0.02f, c.roof - 0.05f}}, -hw * 0.93f, hw * 0.93f);
  if (lod < 2) {
    for (int s = -1; s <= 1; s += 2) {
      float x = hw * 0.915f * (float)s;
      mb.capsule(Vec3(x, c.belt, c.cowl + 0.04f), Vec3(x, c.roof - 0.04f, c.roofFront + 0.05f), 0.028f, 0.026f, 5, 1, false, false);        // A pillar
      mb.capsule(Vec3(x, c.belt, c.trunk - 0.04f), Vec3(x, c.roof - 0.04f, c.roofRear - 0.05f), 0.035f, 0.03f, 5, 1, false, false);        // C pillar
      mb.box(Vec3(x, (c.belt + c.roof) * 0.5f, (c.roofFront + c.roofRear) * 0.5f), Vec3(0.022f, (c.roof - c.belt) * 0.5f, 0.03f));        // B pillar
    }
  }
  // wheels
  for (int s = -1; s <= 1; s += 2) {
    wheel(mb, (hw - 0.02f) * (float)s, c.wheelR, c.wheelZf, c.wheelR, c.wheelW, cs, lod, s > 0);
    wheel(mb, (hw - 0.02f) * (float)s, c.wheelR, c.wheelZr, c.wheelR, c.wheelW, cs, lod, s > 0);
  }
  vaoOff(mb);
  if (lod < 2) {
    // lights: slot 7 glows only when the instance has its lights on
    vst(mb, 0xFFF4D8, SLOT_EMISSIVE, 90, 0, 220);
    for (int s = -1; s <= 1; s += 2) mb.box(Vec3((hw - 0.28f) * (float)s, c.belt - 0.28f, c.L * 0.5f + 0.004f), Vec3(0.16f, 0.055f, 0.01f));
    vst(mb, 0xFF2418, SLOT_EMISSIVE, 90, 0, 200);
    for (int s = -1; s <= 1; s += 2) mb.box(Vec3((hw - 0.25f) * (float)s, c.belt - 0.22f, -c.L * 0.5f - 0.004f), Vec3(0.17f, 0.05f, 0.01f));
    vst(mb, 0x1A1A1A, SLOT_ACCENT, 160);
    mb.box(Vec3(0, c.belt - 0.45f, c.L * 0.5f + 0.003f), Vec3(hw * 0.7f, 0.1f, 0.006f));  // grille / lower intake
    mb.box(Vec3(0, c.clearance + 0.22f, c.L * 0.5f - 0.02f), Vec3(hw * 0.98f, 0.08f, 0.04f));  // bumper
    mb.box(Vec3(0, c.clearance + 0.22f, -c.L * 0.5f + 0.02f), Vec3(hw * 0.98f, 0.08f, 0.04f));
    vst(mb, 0xE8E8E8, SLOT_ACCENT, 160);
    mb.box(Vec3(0, c.belt - 0.38f, -c.L * 0.5f - 0.004f), Vec3(0.17f, 0.07f, 0.004f));  // plate
  }
  if (c.taxi) {
    vst(mb, 0xFFE9A8, SLOT_EMISSIVE, 90, 0, 255);
    mb.box(Vec3(0, c.roof + 0.1f, (c.roofFront + c.roofRear) * 0.5f), Vec3(0.2f, 0.09f, 0.14f));
  }
  if (c.police) {
    vst(mb, 0x1A1A1A, SLOT_ACCENT, 160);
    mb.box(Vec3(0, c.roof + 0.04f, (c.roofFront + c.roofRear) * 0.5f), Vec3(0.55f, 0.04f, 0.14f));
    vst(mb, 0xFF2020, SLOT_EMISSIVE, 60, 0, 255);
    mb.box(Vec3(-0.27f, c.roof + 0.1f, (c.roofFront + c.roofRear) * 0.5f), Vec3(0.25f, 0.06f, 0.12f));
    vst(mb, 0x2040FF, SLOT_EMISSIVE, 60, 0, 255);
    mb.box(Vec3(0.27f, c.roof + 0.1f, (c.roofFront + c.roofRear) * 0.5f), Vec3(0.25f, 0.06f, 0.12f));
  }
}

void buildBus(MeshBuilder& mb, int lod, VehicleSpec* sp) {
  const int cs = lod == 0 ? 12 : 8;
  vbone(mb, 0);
  vao(mb, 0.45f, 1.0f, 0.0f, 2.0f);
  vst(mb, 0xE8E8E8, SLOT_CLOTH1, 130);
  mb.box(Vec3(0, 1.95f, 0), Vec3(1.25f, 1.25f, 5.25f));
  vst(mb, 0x2F7A57, SLOT_CLOTH2, 130);  // lower stripe
  mb.box(Vec3(0, 0.95f, 0), Vec3(1.255f, 0.18f, 5.255f));
  vst(mb, 0x10181D, SLOT_ACCENT, 40);
  for (int s = -1; s <= 1; s += 2) mb.box(Vec3(1.252f * (float)s, 2.25f, -0.2f), Vec3(0.004f, 0.46f, 4.7f));
  mb.box(Vec3(0, 2.3f, 5.252f), Vec3(1.1f, 0.5f, 0.004f));
  mb.box(Vec3(0, 2.3f, -5.252f), Vec3(0.9f, 0.4f, 0.004f));
  vst(mb, 0xFFE2B0, SLOT_EMISSIVE, 80, 0, 90);  // interior glow (visible with lights on)
  for (int s = -1; s <= 1; s += 2) mb.box(Vec3(1.2f * (float)s, 2.25f, -0.2f), Vec3(0.004f, 0.4f, 4.5f));
  if (lod < 2) {
    vst(mb, 0xFF9A20, SLOT_EMISSIVE, 90, 0, 255);
    mb.box(Vec3(0, 3.0f, 5.254f), Vec3(0.6f, 0.1f, 0.004f));
    vst(mb, 0xFFF4D8, SLOT_EMISSIVE, 90, 0, 220);
    for (int s = -1; s <= 1; s += 2) mb.box(Vec3(0.95f * (float)s, 0.75f, 5.254f), Vec3(0.18f, 0.1f, 0.006f));
    vst(mb, 0xFF2418, SLOT_EMISSIVE, 90, 0, 200);
    for (int s = -1; s <= 1; s += 2) mb.box(Vec3(1.0f * (float)s, 0.85f, -5.254f), Vec3(0.2f, 0.08f, 0.006f));
    vst(mb, 0xCCCCCC, SLOT_ACCENT, 150);
    mb.box(Vec3(0, 3.22f, -1.0f), Vec3(0.55f, 0.1f, 1.1f));  // roof AC unit
  }
  for (int s = -1; s <= 1; s += 2) {
    wheel(mb, 1.18f * (float)s, 0.5f, 3.2f, 0.5f, 0.3f, cs, lod, s > 0);
    wheel(mb, 1.18f * (float)s, 0.5f, -2.8f, 0.5f, 0.3f, cs, lod, s > 0);
  }
  vaoOff(mb);
  if (sp) {
    sp->length = 10.6f;
    sp->width = 2.5f;
    sp->height = 3.3f;
  }
}

// ------------------------------------------------------------------------------------------------------------------
// props
void buildJersey(MeshBuilder& mb, int lod) {
  vbone(mb, 0);
  vao(mb, 0.5f, 1.0f, 0.0f, 0.5f);
  vst(mb, 0xB8B4AA, SLOT_CLOTH1, 230);
  crossSection(mb, {{-0.3f, 0.0f}, {0.3f, 0.0f}, {0.26f, 0.3f}, {0.11f, 0.8f}, {-0.11f, 0.8f}, {-0.26f, 0.3f}}, -1.5f, 1.5f);
  if (lod == 0) {
    vst(mb, 0xE02020, SLOT_ACCENT, 160);
    mb.box(Vec3(0, 0.62f, 1.49f), Vec3(0.1f, 0.06f, 0.012f));
  }
  vaoOff(mb);
}
void buildSandbags(MeshBuilder& mb, int lod) {
  vbone(mb, 0);
  vao(mb, 0.45f, 1.0f, 0.0f, 0.9f);
  const int sg = lod == 0 ? 7 : 5, rg = lod == 0 ? 4 : 3;
  Rng rng(77);
  for (int row = 0; row < 4; row++) {
    int n = 6 - (row % 2);
    for (int i = 0; i < n; i++) {
      float x = ((float)i - (float)(n - 1) * 0.5f) * 0.52f + rng.range(-0.02f, 0.02f);
      float y = 0.11f + (float)row * 0.2f;
      u32 col = rng.chance(0.5f) ? 0x8A8060 : 0x7C7358;
      vst(mb, col, SLOT_CLOTH1, 245);
      mb.ellipsoid(Vec3(x, y, 0), Vec3(0.30f, 0.12f, 0.2f), sg, rg);
    }
  }
  vaoOff(mb);
}
void buildCone(MeshBuilder& mb, int lod) {
  vbone(mb, 0);
  vst(mb, 0xF05A10, SLOT_CLOTH1, 160);
  mb.cylinder(Vec3(0, 0.03f, 0), 0.66f, 0.17f, 0.03f, lod == 0 ? 8 : 6, false, true);
  vst(mb, 0xF2F2F2, SLOT_ACCENT, 160);
  mb.cylinder(Vec3(0, 0.30f, 0), 0.12f, 0.108f, 0.087f, lod == 0 ? 8 : 6, false, false);
  vst(mb, 0x1D1D1D, SLOT_GEAR, 220);
  mb.box(Vec3(0, 0.015f, 0), Vec3(0.2f, 0.015f, 0.2f));
}
void buildCrate(MeshBuilder& mb, int lod) {
  vbone(mb, 0);
  vst(mb, 0x4E5A3A, SLOT_CLOTH1, 210);
  mb.box(Vec3(0, 0.25f, 0), Vec3(0.45f, 0.25f, 0.3f));
  if (lod == 0) {
    vst(mb, 0x2E3324, SLOT_ACCENT, 200);
    mb.box(Vec3(0, 0.505f, 0), Vec3(0.46f, 0.008f, 0.31f));
    mb.box(Vec3(0.2f, 0.25f, 0.302f), Vec3(0.03f, 0.2f, 0.004f));
    mb.box(Vec3(-0.2f, 0.25f, 0.302f), Vec3(0.03f, 0.2f, 0.004f));
    vst(mb, 0xC8C040, SLOT_ACCENT, 200);
    mb.box(Vec3(0, 0.3f, 0.302f), Vec3(0.12f, 0.05f, 0.003f));
  }
}
void buildDrum(MeshBuilder& mb, int lod) {
  vbone(mb, 0);
  vst(mb, 0xA03020, SLOT_CLOTH1, 150);
  mb.cylinder(Vec3(0, 0, 0), 0.88f, 0.29f, 0.29f, lod == 0 ? 12 : 8, true, true);
  if (lod == 0) {
    vst(mb, 0x802418, SLOT_CLOTH1, 150);
    for (int i = 0; i < 3; i++) mb.cylinder(Vec3(0, 0.2f + 0.26f * (float)i, 0), 0.03f, 0.298f, 0.298f, 12, false, false);
  }
}
void buildTent(MeshBuilder& mb, int lod) {
  vbone(mb, 0);
  vao(mb, 0.55f, 1.0f, 0.0f, 1.0f);
  vst(mb, 0x59603F, SLOT_CLOTH1, 240);
  crossSection(mb, {{-2.0f, 0.0f}, {2.0f, 0.0f}, {2.0f, 1.8f}, {0.0f, 3.0f}, {-2.0f, 1.8f}}, -3.0f, 3.0f);
  if (lod < 2) {
    vst(mb, 0xFFE2B0, SLOT_EMISSIVE, 80, 0, 160);
    mb.box(Vec3(0, 1.3f, 3.004f), Vec3(0.7f, 1.1f, 0.004f));  // lit entrance
    vst(mb, 0x2B2E26, SLOT_ACCENT, 200);
    mb.box(Vec3(0, 0.2f, 3.0f), Vec3(2.0f, 0.2f, 0.01f));
  }
  vaoOff(mb);
}
void buildSearchlightProp(MeshBuilder& mb, int lod) {
  vbone(mb, 0);
  vst(mb, 0x3A3F34, SLOT_CLOTH1, 190);
  mb.box(Vec3(0, 0.45f, 0), Vec3(0.45f, 0.45f, 0.35f));
  vst(mb, 0x2A2D2A, SLOT_METAL, 120);
  mb.cylinder(Vec3(0, 0.9f, 0), 0.3f, 0.1f, 0.1f, 6, false, true);
  zcyl(mb, 0, 1.38f, -0.1f, 0.6f, 0.34f, 0.38f, lod == 0 ? 12 : 8, true, false);
  vst(mb, 0xFFF3D0, SLOT_EMISSIVE, 60, 0, 255);
  mb.push(mat34FromQTS(qX(kHalfPi), Vec3(0, 1.38f, 0.602f), 1.f));
  mb.disc(Vec3(0, 0, 0), 0.34f, lod == 0 ? 12 : 8, true);
  mb.pop();
}
void buildGenerator(MeshBuilder& mb, int lod) {
  vbone(mb, 0);
  vst(mb, 0x4E5A3A, SLOT_CLOTH1, 200);
  mb.box(Vec3(0, 0.45f, 0), Vec3(0.55f, 0.35f, 0.4f));
  vst(mb, 0x2A2D2A, SLOT_METAL, 120);
  if (lod < 2) {
    mb.cylinder(Vec3(0.35f, 0.8f, -0.2f), 0.4f, 0.045f, 0.04f, 6, false, true);
    mb.box(Vec3(0, 0.06f, 0), Vec3(0.5f, 0.06f, 0.35f));
  }
}

void emptyBuilder(MeshBuilder&) {}

}  // namespace

void buildVehicleLod(u32 modelId, int lod, SkinMeshData* out, VehicleSpec* spec) {
  MeshBuilder mb;
  lod = clampi(lod, 0, 2);
  VehicleSpec local;
  VehicleSpec* sp = spec ? spec : &local;
  switch (modelId) {
    case MODEL_TANK: buildTank(mb, lod, sp); break;
    case MODEL_APC: buildApc(mb, lod, sp); break;
    case MODEL_TRUCK: buildTruck(mb, lod, sp); break;
    case MODEL_HELI: buildHeli(mb, lod, sp); break;
    case MODEL_BUS: buildBus(mb, lod, sp); break;
    case MODEL_CAR_SEDAN: {
      CarSpec c{4.7f, 1.8f, 0.17f, 0.95f, 1.45f, 1.0f, -1.2f, 0.45f, -0.95f, 0.33f, 0.22f, 1.45f, -1.4f, 0xE8E8E8, 0x202020, false, false, false};
      c.paint = 0xDCDCDC;
      buildCar(mb, lod, c);
      break;
    }
    case MODEL_CAR_TAXI: {
      CarSpec c{4.8f, 1.8f, 0.17f, 0.97f, 1.47f, 1.1f, -1.25f, 0.5f, -1.0f, 0.33f, 0.22f, 1.5f, -1.4f, 0xF0C020, 0x202020, false, true, false};
      buildCar(mb, lod, c);
      break;
    }
    case MODEL_CAR_KEI: {
      CarSpec c{3.4f, 1.48f, 0.16f, 0.88f, 1.62f, 0.85f, -1.4f, 0.55f, -1.05f, 0.29f, 0.16f, 1.05f, -1.05f, 0xD8D8D8, 0x202020, false, false, false};
      buildCar(mb, lod, c);
      break;
    }
    case MODEL_POLICE: {
      CarSpec c{4.8f, 1.8f, 0.17f, 0.97f, 1.45f, 1.1f, -1.25f, 0.5f, -1.0f, 0.33f, 0.22f, 1.5f, -1.4f, 0xEEEEEE, 0x141414, true, false, true};
      buildCar(mb, lod, c);
      break;
    }
    case MODEL_VAN: {
      CarSpec c{4.7f, 1.7f, 0.2f, 1.0f, 1.98f, 1.1f, -2.0f, 0.7f, -0.3f, 0.32f, 0.2f, 1.45f, -1.3f, 0xD8D8D8, 0x202020, false, false, false};
      buildCar(mb, lod, c);
      break;
    }
    default: emptyBuilder(mb); break;
  }
  mb.appendToSkin(*out);
}

void buildPropLod(u32 modelId, int lod, SkinMeshData* out) {
  MeshBuilder mb;
  lod = clampi(lod, 0, 2);
  switch (modelId) {
    case MODEL_JERSEY: buildJersey(mb, lod); break;
    case MODEL_SANDBAGS: buildSandbags(mb, lod); break;
    case MODEL_CONE: buildCone(mb, lod); break;
    case MODEL_CRATE: buildCrate(mb, lod); break;
    case MODEL_DRUM: buildDrum(mb, lod); break;
    case MODEL_TENT: buildTent(mb, lod); break;
    case MODEL_SEARCHLIGHT: buildSearchlightProp(mb, lod); break;
    case MODEL_GENERATOR: buildGenerator(mb, lod); break;
    default: break;
  }
  mb.appendToSkin(*out);
}

}  // namespace ob
