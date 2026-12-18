// Outbreak Bench - procedural Tokyo style city (static geometry, walk grid and placement data).
#pragma once

#include <vector>

#include "assets/mesh_builder.h"
#include "assets/models.h"
#include "core/mathx.h"
#include "gfx/renderer.h"

namespace ob {

struct ParkedVehicle {
  u16 model = 0;
  float x = 0, z = 0, yaw = 0;
  float pitch = 0, roll = 0;
  u32 tint = 0x80808080u;
  u32 flags = 0;  // InstFlags
};

struct LampSpot {
  Vec3 pos;
  Vec3 color;
  float radius = 12.f;
  u8 kind = 0;  // 0 street lamp, 1 neon, 2 signal red, 3 signal green
};

struct Rect2 {
  float x0 = 0, z0 = 0, x1 = 0, z1 = 0;
};

struct RoadLine {
  float pos = 0;       // centre line coordinate (x for N-S roads, z for E-W roads)
  float carriage = 8;  // carriageway width
  float sidewalk = 2.5f;
  bool main = false;
};

struct CityData {
  StaticSceneData scene;
  float half = 360.f;  // playable half extent
  // walk grid (1 = walkable, 0 = blocked), 2 m cells
  float cell = 2.f;
  int gn = 0;
  float g0 = 0;
  std::vector<u8> walk;
  std::vector<RoadLine> roadsX;  // N-S roads (constant x)
  std::vector<RoadLine> roadsZ;  // E-W roads (constant z)
  std::vector<Rect2> buildings;
  std::vector<float> buildingHeights;
  std::vector<ParkedVehicle> parked;
  std::vector<LampSpot> lamps;
  std::vector<Vec3> rooftops;      // flat roofs: building centre x, roof height, centre z
  std::vector<Rect2> rooftopRects;  // footprint of each flat roof (same order as rooftops)
  Vec3 crossing{0, 0, 0};
  float viaductZ = -180.f, viaductY = 8.f;
  float bridgeZ = -48.f, bridgeY = 5.6f;
  u32 vertexCount = 0, triangleCount = 0, chunkCount = 0;

  bool walkable(float x, float z) const {
    int ix = (int)((x - g0) / cell), iz = (int)((z - g0) / cell);
    if (ix < 0 || iz < 0 || ix >= gn || iz >= gn) return false;
    return walk[(size_t)iz * (size_t)gn + (size_t)ix] != 0;
  }
};

void buildCity(CityData* out, u32 seed);

}  // namespace ob
