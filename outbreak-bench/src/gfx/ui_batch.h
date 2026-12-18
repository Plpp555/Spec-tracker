// Outbreak Bench - immediate mode 2D batcher for the HUD, menus and result screens.
#pragma once

#include <string>
#include <vector>

#include "gfx/gpu_types.h"

namespace ob {

enum class TextAlign { Left, Center, Right };

constexpr u32 rgba8(u32 r, u32 g, u32 b, u32 a = 255) { return r | (g << 8) | (b << 16) | (a << 24); }
inline u32 withAlpha(u32 c, float a) { return (c & 0x00ffffffu) | ((u32)(saturate(a) * 255.f + 0.5f) << 24); }

class UiBatch {
 public:
  void begin(float w, float h) {
    v_.clear();
    w_ = w;
    h_ = h;
  }
  float width() const { return w_; }
  float height() const { return h_; }
  void rect(float x, float y, float w, float h, u32 color);
  void rectV(float x, float y, float w, float h, u32 top, u32 bottom);
  void rectOutline(float x, float y, float w, float h, float t, u32 color);
  void line(float x0, float y0, float x1, float y1, float thickness, u32 color);
  // Draws UTF-8 text; (x, y) is the top left of the line box. Returns the advance width.
  float text(const char* s, float x, float y, float size, u32 color, TextAlign a = TextAlign::Left);
  float text(const std::string& s, float x, float y, float size, u32 color, TextAlign a = TextAlign::Left) { return text(s.c_str(), x, y, size, color, a); }
  float textShadow(const char* s, float x, float y, float size, u32 color, TextAlign a = TextAlign::Left);
  float textWidth(const char* s, float size) const;
  const UiVertex* data() const { return v_.data(); }
  u32 count() const { return (u32)v_.size(); }

 private:
  void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, u32 c0, u32 c1);
  std::vector<UiVertex> v_;
  float w_ = 1, h_ = 1;
};

}  // namespace ob
