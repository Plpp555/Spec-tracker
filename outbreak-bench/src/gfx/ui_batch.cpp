#include "gfx/ui_batch.h"

#include <algorithm>
#include <cmath>

#include "gen/atlas_data.h"

namespace ob {

namespace {
const GlyphRec* findGlyph(u32 cp) {
  size_t lo = 0, hi = kGlyphCount;
  while (lo < hi) {
    size_t mid = (lo + hi) / 2;
    if (kGlyphs[mid].cp < cp) lo = mid + 1;
    else hi = mid;
  }
  if (lo < kGlyphCount && kGlyphs[lo].cp == cp) return &kGlyphs[lo];
  return nullptr;
}

u32 nextCodepoint(const char*& p) {
  const unsigned char* s = (const unsigned char*)p;
  u32 c = *s;
  if (c < 0x80) {
    p += 1;
    return c;
  }
  if ((c >> 5) == 6 && s[1]) {
    p += 2;
    return ((c & 31) << 6) | (s[1] & 63);
  }
  if ((c >> 4) == 14 && s[1] && s[2]) {
    p += 3;
    return ((c & 15) << 12) | ((s[1] & 63) << 6) | (s[2] & 63);
  }
  if ((c >> 3) == 30 && s[1] && s[2] && s[3]) {
    p += 4;
    return ((c & 7) << 18) | ((s[1] & 63) << 12) | ((s[2] & 63) << 6) | (s[3] & 63);
  }
  p += 1;
  return '?';
}
}  // namespace

void UiBatch::quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, u32 c0, u32 c1) {
  UiVertex a{x0, y0, u0, v0, c0}, b{x1, y0, u1, v0, c0}, c{x1, y1, u1, v1, c1}, d{x0, y1, u0, v1, c1};
  v_.push_back(a);
  v_.push_back(b);
  v_.push_back(c);
  v_.push_back(a);
  v_.push_back(c);
  v_.push_back(d);
}

void UiBatch::rect(float x, float y, float w, float h, u32 color) { rectV(x, y, w, h, color, color); }

void UiBatch::rectV(float x, float y, float w, float h, u32 top, u32 bottom) {
  const float u = ((float)kFontWhiteX + 0.5f) / (float)kFontAtlasW, v = ((float)kFontWhiteY + 0.5f) / (float)kFontAtlasH;
  quad(x, y, x + w, y + h, u, v, u, v, top, bottom);
}

void UiBatch::rectOutline(float x, float y, float w, float h, float t, u32 c) {
  rect(x, y, w, t, c);
  rect(x, y + h - t, w, t, c);
  rect(x, y + t, t, h - 2 * t, c);
  rect(x + w - t, y + t, t, h - 2 * t, c);
}

void UiBatch::line(float x0, float y0, float x1, float y1, float t, u32 c) {
  float dx = x1 - x0, dy = y1 - y0;
  float l = std::sqrt(dx * dx + dy * dy);
  if (l < 1e-4f) return;
  float nx = -dy / l * t * 0.5f, ny = dx / l * t * 0.5f;
  const float u = ((float)kFontWhiteX + 0.5f) / (float)kFontAtlasW, v = ((float)kFontWhiteY + 0.5f) / (float)kFontAtlasH;
  UiVertex a{x0 + nx, y0 + ny, u, v, c}, b{x1 + nx, y1 + ny, u, v, c}, cc{x1 - nx, y1 - ny, u, v, c}, d{x0 - nx, y0 - ny, u, v, c};
  v_.push_back(a);
  v_.push_back(b);
  v_.push_back(cc);
  v_.push_back(a);
  v_.push_back(cc);
  v_.push_back(d);
}

float UiBatch::textWidth(const char* s, float size) const {
  const float k = size / (float)kFontPx;
  float w = 0;
  while (*s) {
    u32 cp = nextCodepoint(s);
    const GlyphRec* g = findGlyph(cp);
    if (!g) g = findGlyph('?');
    if (g) w += (float)g->adv16 / 16.f * k;
  }
  return w;
}

float UiBatch::text(const char* s, float x, float y, float size, u32 color, TextAlign align) {
  const float k = size / (float)kFontPx;
  float width = textWidth(s, size);
  if (align == TextAlign::Center) x -= width * 0.5f;
  else if (align == TextAlign::Right) x -= width;
  const float baseline = y + (float)kFontAscent * k;
  const float iw = 1.f / (float)kFontAtlasW, ih = 1.f / (float)kFontAtlasH;
  float pen = x;
  while (*s) {
    u32 cp = nextCodepoint(s);
    const GlyphRec* g = findGlyph(cp);
    if (!g) g = findGlyph('?');
    if (!g) continue;
    if (g->w > 0) {
      float x0 = std::floor(pen + (float)g->xoff * k + 0.5f), y0 = std::floor(baseline + (float)g->yoff * k + 0.5f);
      quad(x0, y0, x0 + (float)g->w * k, y0 + (float)g->h * k, (float)g->x * iw, (float)g->y * ih, (float)(g->x + g->w) * iw, (float)(g->y + g->h) * ih, color, color);
    }
    pen += (float)g->adv16 / 16.f * k;
  }
  return width;
}

float UiBatch::textShadow(const char* s, float x, float y, float size, u32 color, TextAlign align) {
  float o = std::max(1.f, size * 0.07f);
  text(s, x + o, y + o, size, rgba8(0, 0, 0, (u32)(((color >> 24) & 255) * 0.75f)), align);
  return text(s, x, y, size, color, align);
}

}  // namespace ob
