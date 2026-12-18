// Outbreak Bench - procedural textures and embedded atlases.
#pragma once

#include <vector>

#include "core/mathx.h"
#include "gen/atlas_data.h"

namespace ob {

struct TextureSet {
  std::vector<u8> noise;      // 256x256 RGBA8, tileable fbm
  std::vector<u8> particles;  // 512x512 RGBA8, 4x4 sprites of 128x128
  std::vector<u8> font;       // kFontAtlasW x kFontAtlasH R8
  std::vector<u8> signs;      // kSignAtlasW x kSignAtlasH RG8 (R = text, G = border)
  u32 noiseSize = 256, particleSize = 512;
};

// Particle sprite indices (row-major in the 4x4 atlas)
enum Sprite : u32 {
  SPR_PUFF = 0,
  SPR_CLOUD = 1,
  SPR_FIRE = 2,
  SPR_SPARK = 3,
  SPR_MUZZLE = 4,
  SPR_GLOW = 5,
  SPR_BLOOD = 6,
  SPR_SCORCH = 7,
  SPR_RING = 8,
  SPR_STREAK = 9,
  SPR_DEBRIS = 10,
  SPR_RIPPLE = 11,
  SPR_WISP = 12,
  SPR_FIRE2 = 13,
  SPR_SMOKE_DARK = 14,
  SPR_STAR = 15,
};

// Decodes the embedded PNG atlases and generates the procedural textures (uses the job system).
bool buildTextures(TextureSet* out);

// Signs: pick an entry of a given kind ('h','w','v','s','b'); returns index into kSigns or -1
int pickSign(char kind, u32 hash);
// index of the sign with exactly this text (or -1)
int findSign(const char* text);
// UV rectangle (u0,v0,u1,v1) of a sign, inset by half a texel
void signUV(int signIndex, float* u0, float* v0, float* u1, float* v1);

}  // namespace ob
