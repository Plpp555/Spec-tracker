#include "assets/textures.h"

#include <cstring>

#include <algorithm>
#include <cmath>

#include "core/common.h"
#include "core/jobs.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#include "stb_image.h"

namespace ob {

namespace {

inline float smooth(float a, float b, float x) {
  float t = saturate((x - a) / (b - a));
  return t * t * (3.f - 2.f * t);
}

// returns rgba in 0..1
struct Px {
  float r, g, b, a;
};

float fbmT(float x, float y, int period, u32 seed) { return fbm2T(x, y, period, 5, seed); }

Px spriteAt(u32 id, float u, float v) {
  // u,v in [-1,1]
  float r = std::sqrt(u * u + v * v);
  float edge = smooth(1.f, 0.55f, r);
  float nx = u * 0.5f + 0.5f, ny = v * 0.5f + 0.5f;
  switch (id) {
    case SPR_PUFF: {
      float n = fbmT(nx * 4.f, ny * 4.f, 4, 11);
      float a = edge * (0.55f + 0.7f * n);
      a = saturate(a * a * 1.5f);
      return {1, 1, 1, a * edge};
    }
    case SPR_CLOUD: {
      float n = fbmT(nx * 6.f, ny * 6.f, 6, 23);
      float n2 = fbmT(nx * 14.f + 3.f, ny * 14.f, 14, 5);
      float a = smooth(0.25f, 0.8f, n * 1.2f + n2 * 0.4f - r * 0.55f);
      a *= smooth(1.f, 0.7f, r);
      float shade = 0.6f + 0.5f * n2;
      return {shade, shade, shade, a};
    }
    case SPR_FIRE:
    case SPR_FIRE2: {
      float yy = v * 0.5f + 0.5f;  // 0 top .. 1 bottom (sprite space)
      float w = (1.f - yy) * 0.85f + 0.15f;
      float xs = u / std::max(0.25f, 0.9f * (0.25f + 0.75f * yy));
      float n = fbmT(nx * 5.f + (id == SPR_FIRE2 ? 7.f : 0.f), ny * 5.f, 5, id == SPR_FIRE ? 31 : 77);
      float shape = 1.f - std::sqrt(xs * xs * 1.2f + std::pow(std::max(0.f, (yy - 0.55f) * 2.2f), 2.f) + std::pow(std::max(0.f, (0.35f - yy)) * 1.9f, 2.f));
      float d = shape + (n - 0.5f) * 0.9f;
      float a = smooth(0.0f, 0.5f, d);
      float hot = smooth(0.2f, 0.9f, d);
      Px p;
      p.r = 1.f;
      p.g = 0.25f + 0.65f * hot;
      p.b = 0.05f + 0.55f * hot * hot;
      p.a = a * w;
      return p;
    }
    case SPR_SPARK: {
      float c = std::exp(-r * r * 18.f);
      float h = std::exp(-r * r * 3.5f) * 0.25f;
      float a = saturate(c + h);
      return {1.f, 0.85f + 0.15f * c, 0.6f + 0.4f * c, a * smooth(1.f, 0.8f, r)};
    }
    case SPR_MUZZLE: {
      float ang = std::atan2(v, u);
      float spikes = std::pow(std::abs(std::cos(ang * 3.f)), 6.f) * 0.9f + std::pow(std::abs(std::cos(ang * 1.f + 0.4f)), 40.f) * 0.8f;
      float a = saturate(std::exp(-r * 4.5f) * 1.2f + spikes * smooth(1.f, 0.0f, r) * 0.9f);
      float core = std::exp(-r * r * 14.f);
      return {1.f, 0.78f + 0.2f * core, 0.45f + 0.5f * core, a * smooth(1.f, 0.85f, r)};
    }
    case SPR_GLOW: {
      float a = std::exp(-r * r * 4.f) * 0.9f + std::exp(-std::pow((r - 0.72f) * 9.f, 2.f)) * 0.12f;
      return {1, 1, 1, a * smooth(1.f, 0.9f, r)};
    }
    case SPR_BLOOD: {
      float n = fbmT(nx * 5.f + 2.f, ny * 5.f, 5, 91);
      float ang = std::atan2(v, u);
      float blob = 0.55f + 0.18f * std::sin(ang * 5.f + n * 6.f) + (n - 0.5f) * 0.55f;
      float a = smooth(blob + 0.05f, blob - 0.12f, r);
      // droplets
      float dn = fbmT(nx * 16.f, ny * 16.f, 16, 4);
      a = std::max(a, smooth(0.72f, 0.78f, dn) * smooth(0.98f, 0.55f, r));
      return {0.55f, 0.02f, 0.02f, a};
    }
    case SPR_SCORCH: {
      float n = fbmT(nx * 6.f, ny * 6.f, 6, 17);
      float a = smooth(0.95f, 0.1f, r + (n - 0.5f) * 0.9f);
      return {0.05f, 0.045f, 0.04f, a * 0.85f};
    }
    case SPR_RING: {
      float a = std::exp(-std::pow((r - 0.8f) * 9.f, 2.f));
      return {1, 1, 1, a};
    }
    case SPR_STREAK: {
      float a = std::exp(-v * v * 40.f) * smooth(1.f, 0.4f, std::abs(u));
      return {1, 1, 1, a};
    }
    case SPR_DEBRIS: {
      float ang = std::atan2(v, u);
      float rr = 0.55f + 0.25f * std::sin(ang * 3.f + 1.f) + 0.15f * std::sin(ang * 7.f);
      float a = smooth(rr + 0.04f, rr - 0.04f, r);
      float sh = 0.55f + 0.45f * (u * 0.5f + 0.5f);
      return {sh, sh, sh, a};
    }
    case SPR_RIPPLE: {
      float a = std::exp(-std::pow((r - 0.55f) * 10.f, 2.f)) * smooth(1.f, 0.6f, r) * 0.9f;
      return {1, 1, 1, a};
    }
    case SPR_WISP: {
      float n = fbmT(nx * 3.f + 5.f, ny * 7.f, 7, 52);
      float a = smooth(0.35f, 0.75f, n) * smooth(1.f, 0.4f, r) * 0.8f;
      return {1, 1, 1, a};
    }
    case SPR_SMOKE_DARK: {
      float n = fbmT(nx * 5.f, ny * 5.f, 5, 61);
      float a = smooth(0.3f, 0.75f, n + (1.f - r) * 0.45f - 0.2f) * smooth(1.f, 0.75f, r);
      float s = 0.35f + 0.4f * n;
      return {s, s, s, a};
    }
    case SPR_STAR:
    default: {
      float a = std::exp(-std::abs(u) * 14.f) * std::exp(-std::abs(v) * 2.2f) + std::exp(-std::abs(v) * 14.f) * std::exp(-std::abs(u) * 2.2f);
      a = saturate(a + std::exp(-r * r * 20.f));
      return {1, 1, 1, a * smooth(1.f, 0.7f, r)};
    }
  }
}

}  // namespace

bool buildTextures(TextureSet* out) {
  // ---- embedded atlases ----------------------------------------------------------------------------------------
  {
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load_from_memory(kFontPng, (int)kFontPngSize, &w, &h, &n, 1);
    if (!px || w != kFontAtlasW || h != kFontAtlasH) {
      OB_ERR("Embedded font atlas could not be decoded");
      return false;
    }
    out->font.assign(px, px + (size_t)w * h);
    stbi_image_free(px);
    px = stbi_load_from_memory(kSignPng, (int)kSignPngSize, &w, &h, &n, 2);
    if (!px || w != kSignAtlasW || h != kSignAtlasH) {
      OB_ERR("Embedded sign atlas could not be decoded");
      return false;
    }
    out->signs.assign(px, px + (size_t)w * h * 2);
    stbi_image_free(px);
  }
  // ---- procedural: noise ----------------------------------------------------------------------------------------
  {
    const u32 N = out->noiseSize;
    out->noise.resize((size_t)N * N * 4);
    jobs().parallelFor(N, 4, [&](u32 b, u32 e, u32) {
      for (u32 y = b; y < e; y++)
        for (u32 x = 0; x < N; x++) {
          float fx = (float)x / (float)N * 8.f, fy = (float)y / (float)N * 8.f;
          u8* p = &out->noise[((size_t)y * N + x) * 4];
          p[0] = unorm8(fbm2T(fx, fy, 8, 5, 101));
          p[1] = unorm8(fbm2T(fx, fy, 8, 5, 202));
          p[2] = unorm8(valueNoise2T(fx * 4.f, fy * 4.f, 32, 303));
          p[3] = unorm8(valueNoise2T(fx * 8.f, fy * 8.f, 64, 404));
        }
    });
  }
  // ---- procedural: particle atlas ---------------------------------------------------------------------------------
  {
    const u32 S = out->particleSize, T = S / 4;
    out->particles.assign((size_t)S * S * 4, 0);
    jobs().parallelFor(S, 8, [&](u32 b, u32 e, u32) {
      for (u32 y = b; y < e; y++)
        for (u32 x = 0; x < S; x++) {
          u32 id = (y / T) * 4 + (x / T);
          float u = ((float)(x % T) + 0.5f) / (float)T * 2.f - 1.f;
          float v = ((float)(y % T) + 0.5f) / (float)T * 2.f - 1.f;
          Px p = spriteAt(id, u, v);
          // keep a transparent border so bilinear/mip filtering never bleeds neighbouring sprites
          float border = smooth(1.f, 0.9f, std::max(std::abs(u), std::abs(v)));
          p.a *= border;
          u8* d = &out->particles[((size_t)y * S + x) * 4];
          d[0] = unorm8(p.r);
          d[1] = unorm8(p.g);
          d[2] = unorm8(p.b);
          d[3] = unorm8(p.a);
        }
    });
  }
  return true;
}

int pickSign(char kind, u32 hash) {
  int n = 0;
  for (size_t i = 0; i < kSignCount; i++)
    if (kSigns[i].kind == kind) n++;
  if (n == 0) return -1;
  int k = (int)(hash % (u32)n);
  for (size_t i = 0; i < kSignCount; i++)
    if (kSigns[i].kind == kind && k-- == 0) return (int)i;
  return -1;
}

int findSign(const char* text) {
  for (size_t i = 0; i < kSignCount; i++)
    if (std::strcmp(kSigns[i].text, text) == 0) return (int)i;
  return -1;
}

void signUV(int i, float* u0, float* v0, float* u1, float* v1) {
  const SignRec& s = kSigns[i];
  const float iw = 1.f / (float)kSignAtlasW, ih = 1.f / (float)kSignAtlasH;
  *u0 = ((float)s.x + 0.5f) * iw;
  *v0 = ((float)s.y + 0.5f) * ih;
  *u1 = ((float)(s.x + s.w) - 0.5f) * iw;
  *v1 = ((float)(s.y + s.h) - 0.5f) * ih;
}

}  // namespace ob
