// Outbreak Bench - user interface: boot, menu, test screens and results (immediate mode, drawn with UiBatch).
#include <cmath>

#include "app/app.h"
#include "core/jobs.h"
#include "core/sysinfo.h"

namespace ob {

namespace {

// ---- palette -----------------------------------------------------------------------------------------------------
constexpr u32 C_PANEL = rgba8(12, 16, 22, 218);
constexpr u32 C_LINE = rgba8(255, 255, 255, 36);
constexpr u32 C_TEXT = rgba8(238, 241, 245);
constexpr u32 C_DIM = rgba8(150, 162, 176);
constexpr u32 C_FAINT = rgba8(96, 108, 122);
constexpr u32 C_RED = rgba8(232, 68, 54);
constexpr u32 C_AMBER = rgba8(255, 180, 66);
constexpr u32 C_GREEN = rgba8(100, 208, 132);
constexpr u32 C_TEAL = rgba8(88, 204, 220);

const char* kBootText[6] = {"テクスチャを生成しています", "レンダラーを初期化しています", "都市を生成しています",
                            "都市ジオメトリを転送しています", "キャラクターと車両を生成しています", "シミュレーションを準備しています"};

struct Gui {
  UiBatch* b = nullptr;
  float s = 1.f, ox = 0.f, oy = 0.f, W = 1000.f, H = 720.f;
  float px = 0, py = 0, pressX = 0, pressY = 0;
  bool down = false, downEdge = false, upEdge = false;

  void rect(float x, float y, float w, float h, u32 c) { b->rect(ox + x * s, oy + y * s, w * s, h * s, c); }
  void rectV(float x, float y, float w, float h, u32 top, u32 bottom) { b->rectV(ox + x * s, oy + y * s, w * s, h * s, top, bottom); }
  void outline(float x, float y, float w, float h, float t, u32 c) { b->rectOutline(ox + x * s, oy + y * s, w * s, h * s, t * s, c); }
  void line(float x0, float y0, float x1, float y1, float t, u32 c) { b->line(ox + x0 * s, oy + y0 * s, ox + x1 * s, oy + y1 * s, t * s, c); }
  float text(const std::string& str, float x, float y, float size, u32 c, TextAlign a = TextAlign::Left) {
    return b->text(str.c_str(), ox + x * s, oy + y * s, size * s, c, a) / s;
  }
  float textS(const std::string& str, float x, float y, float size, u32 c, TextAlign a = TextAlign::Left) {
    return b->textShadow(str.c_str(), ox + x * s, oy + y * s, size * s, c, a) / s;
  }
  float tw(const std::string& str, float size) const { return b->textWidth(str.c_str(), size * s) / s; }

  bool inside(float x, float y, float w, float h, float qx, float qy) const {
    const float ux = (qx - ox) / s, uy = (qy - oy) / s;
    return ux >= x && ux <= x + w && uy >= y && uy <= y + h;
  }
  bool hover(float x, float y, float w, float h) const { return inside(x, y, w, h, px, py); }
  bool held(float x, float y, float w, float h) const { return down && inside(x, y, w, h, pressX, pressY) && hover(x, y, w, h); }
  bool clicked(float x, float y, float w, float h) const { return upEdge && inside(x, y, w, h, pressX, pressY) && inside(x, y, w, h, px, py); }
};

std::string fmtInt(long long v) {
  std::string s = std::to_string(v < 0 ? -v : v), out;
  for (size_t i = 0; i < s.size(); i++) {
    if (i > 0 && (s.size() - i) % 3 == 0) out += ',';
    out += s[i];
  }
  return v < 0 ? "-" + out : out;
}

std::string fmt(const char* f, ...) {
  char b[256];
  va_list ap;
  va_start(ap, f);
  std::vsnprintf(b, sizeof b, f, ap);
  va_end(ap);
  return b;
}

// Line breaking: after spaces and between CJK characters, never inside an ASCII word and (kinsoku) never before closing
// punctuation or after an opening bracket.
bool noLineStart(u32 cp) {
  switch (cp) {
    case 0x3001: case 0x3002: case 0xff0c: case 0xff0e: case 0x30fb: case 0xff1a: case 0xff1b: case 0xff01: case 0xff1f:
    case 0xff09: case 0x3015: case 0xff3d: case 0xff5d: case 0x3009: case 0x300b: case 0x300d: case 0x300f: case 0x3011:
    case 0x30fc: case 0x3005: case 0x301c: case 0x3063: case 0x30c3: case 0x3083: case 0x3085: case 0x3087: case 0x30e3:
    case 0x30e5: case 0x30e7: case ')': case ']': case '}': case ',': case '.': case ';': case ':': case '!': case '?':
    case '%':
      return true;
    default:
      return false;
  }
}
bool noLineEnd(u32 cp) {
  switch (cp) {
    case 0xff08: case 0x3014: case 0xff3b: case 0xff5b: case 0x3008: case 0x300a: case 0x300c: case 0x300e: case 0x3010:
    case '(': case '[': case '{':
      return true;
    default:
      return false;
  }
}

// UTF-8 aware word wrap; returns the height of the wrapped block
float wrapText(Gui& g, const std::string& s, float x, float y, float maxW, float size, u32 color, float lineH, bool draw = true) {
  std::string line;
  float yy = y;
  size_t i = 0;
  auto flush = [&](size_t keep) {
    if (draw) g.text(line.substr(0, keep), x, yy, size, color);
    yy += lineH;
  };
  size_t keepEnd = std::string::npos, restStart = 0;  // last break opportunity inside `line`
  bool pendingSpace = false;
  u32 prev = 0;
  while (i < s.size()) {
    const unsigned char c = (unsigned char)s[i];
    size_t n = 1;
    u32 cp = c;
    if (c >= 0xf0) { n = 4; cp = c & 7u; }
    else if (c >= 0xe0) { n = 3; cp = c & 15u; }
    else if (c >= 0xc0) { n = 2; cp = c & 31u; }
    if (i + n > s.size()) n = s.size() - i;
    for (size_t k = 1; k < n; k++) cp = (cp << 6) | ((unsigned char)s[i + k] & 63u);
    const std::string ch = s.substr(i, n);
    i += n;
    if (cp == '\n') {
      flush(line.size());
      line.clear();
      keepEnd = std::string::npos;
      pendingSpace = false;
      prev = 0;
      continue;
    }
    if (cp == ' ') {
      if (!line.empty()) pendingSpace = true;
      continue;
    }
    // is a break allowed between the previous character and this one?
    if (!line.empty() && (pendingSpace || ((prev >= 0x80 || cp >= 0x80) && !noLineStart(cp) && !noLineEnd(prev)))) {
      keepEnd = line.size();
      restStart = line.size() + (pendingSpace ? 1 : 0);
    }
    if (pendingSpace) {
      line += ' ';
      pendingSpace = false;
    }
    if (!line.empty() && g.tw(line + ch, size) > maxW) {
      if (keepEnd != std::string::npos && keepEnd > 0) {
        flush(keepEnd);
        line = line.substr(std::min(restStart, line.size()));
      } else {
        flush(line.size());
        line.clear();
      }
      keepEnd = std::string::npos;
    }
    line += ch;
    prev = cp;
  }
  if (!line.empty()) flush(line.size());
  return yy - y;
}

bool button(Gui& g, float x, float y, float w, float h, const std::string& label, bool primary, bool enabled = true, float size = 22.f) {
  const bool hov = enabled && g.hover(x, y, w, h), held = enabled && g.held(x, y, w, h);
  u32 fill;
  if (!enabled) fill = rgba8(34, 40, 48, 200);
  else if (primary) fill = held ? rgba8(176, 44, 34) : (hov ? rgba8(248, 88, 72) : C_RED);
  else fill = held ? rgba8(58, 68, 82) : (hov ? rgba8(46, 56, 70) : rgba8(30, 38, 48, 235));
  g.rect(x, y, w, h, fill);
  g.outline(x, y, w, h, 1.f, primary ? rgba8(255, 150, 130, 120) : C_LINE);
  g.text(label, x + w * 0.5f, y + h * 0.5f - size * 0.80f, size, enabled ? C_TEXT : C_FAINT, TextAlign::Center);
  return enabled && g.clicked(x, y, w, h);
}

void panel(Gui& g, float x, float y, float w, float h, u32 fill = C_PANEL) {
  g.rect(x, y, w, h, fill);
  g.outline(x, y, w, h, 1.f, C_LINE);
}

void progressBar(Gui& g, float x, float y, float w, float h, float frac, u32 color) {
  frac = std::min(1.f, std::max(0.f, frac));
  g.rect(x, y, w, h, rgba8(255, 255, 255, 30));
  if (frac > 0.f) g.rectV(x, y, w * frac, h, color, withAlpha(color, 0.72f));
}

u32 fpsColor(double fps) { return fps >= 55.0 ? C_GREEN : (fps >= 28.0 ? C_AMBER : C_RED); }

double niceCeil(double v) {
  if (v <= 0) return 10.0;
  const double e = std::pow(10.0, std::floor(std::log10(v)));
  const double f = v / e;
  const double n = f <= 1 ? 1 : (f <= 2 ? 2 : (f <= 2.5 ? 2.5 : (f <= 5 ? 5 : 10)));
  return n * e;
}

void lineChart(Gui& g, float x, float y, float w, float h, const std::vector<float>& v, u32 color, const char* unit) {
  panel(g, x, y, w, h, rgba8(8, 11, 15, 230));
  if (v.size() < 2) return;
  float mx = 0.f;
  for (float f : v) mx = std::max(mx, f);
  {  // a single extreme outlier (e.g. one very short frame) must not flatten the whole curve
    std::vector<float> sorted(v);
    std::sort(sorted.begin(), sorted.end());
    const float p95 = sorted[std::min(sorted.size() - 1, (size_t)((double)sorted.size() * 0.95))];
    if (p95 > 0.f && mx > p95 * 2.5f) mx = p95 * 1.5f;
  }
  const double top = niceCeil((double)mx * 1.08);
  const float pl = 46.f, pr = 10.f, pt = 12.f, pb = 14.f;
  const float cx = x + pl, cy = y + pt, cw = w - pl - pr, ch = h - pt - pb;
  for (int i = 0; i <= 4; i++) {
    const float yy = cy + ch * (float)i / 4.f;
    g.rect(cx, yy, cw, 1.f, rgba8(255, 255, 255, i == 4 ? 70 : 26));
    g.text(fmt("%.0f", top * (1.0 - (double)i / 4.0)), cx - 6.f, yy - 8.f, 13.f, C_FAINT, TextAlign::Right);
  }
  const size_t n = v.size();
  const float cwBar = cw / (float)(n - 1);
  for (size_t i = 0; i + 1 < n; i++) {
    const float x0 = cx + cwBar * (float)i, x1 = cx + cwBar * (float)(i + 1);
    const float y0 = cy + ch * (1.f - std::min(1.f, (float)((double)v[i] / top))), y1 = cy + ch * (1.f - std::min(1.f, (float)((double)v[i + 1] / top)));
    const float ym = std::min(y0, y1);
    g.rectV(x0, ym, x1 - x0 + 0.5f, cy + ch - ym, withAlpha(color, 0.30f), withAlpha(color, 0.03f));
    g.line(x0, y0, x1, y1, 2.f, color);
  }
  if (unit && *unit) g.text(unit, x + w - 8.f, y + 4.f, 12.f, C_FAINT, TextAlign::Right);
}

std::string timeText(double sec) {
  const int s = (int)sec;
  return fmt("%d:%02d", s / 60, s % 60);
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------------
void App::uiBegin() {
  float pw = (float)(renderer_.hasWindow() ? renderer_.presentWidth() : opt_.offscreenW);
  float ph = (float)(renderer_.hasWindow() ? renderer_.presentHeight() : opt_.offscreenH);
  if (pw < 2.f) pw = 2.f;
  if (ph < 2.f) ph = 2.f;
  ui_.begin(pw, ph);
  uiScale_ = std::min(ph / 720.f, pw / 1000.f);
  uiW_ = pw / uiScale_;
  uiH_ = 720.f;
  uiOx_ = 0.f;
  uiOy_ = std::max(0.f, (ph - 720.f * uiScale_) * 0.5f);
}

void App::pictureRect(float* x, float* y, float* w, float* h) const {
  const float pw = (float)(renderer_.hasWindow() ? renderer_.presentWidth() : opt_.offscreenW);
  const float ph = (float)(renderer_.hasWindow() ? renderer_.presentHeight() : opt_.offscreenH);
  const RenderConfig& rc = renderer_.config();
  const float ia = (float)rc.width / (float)rc.height, ta = pw / ph;
  float sw = pw, sh = ph;
  if (ta > ia) sw = ph * ia;
  else sh = pw / ia;
  *x = (pw - sw) * 0.5f;
  *y = (ph - sh) * 0.5f;
  *w = sw;
  *h = sh;
}

// ---------------------------------------------------------------------------------------------------------------------
// boot / prepare / fatal
void App::drawBoot() {
  Gui g;
  g.b = &ui_;
  g.s = uiScale_;
  g.ox = uiOx_;
  g.oy = uiOy_;
  g.W = uiW_;
  const float cx = uiW_ * 0.5f;
  g.rect(cx - 260.f, 236.f, 4.f, 100.f, C_RED);
  g.text("OUTBREAK BENCH", cx - 236.f, 232.f, 60.f, C_TEXT);
  g.text("ゾンビ襲来 ― 都市防衛シネマティック・ベンチマーク", cx - 232.f, 302.f, 20.f, C_DIM);
  const int st = std::min(bootStage_, 5);
  progressBar(g, cx - 260.f, 408.f, 520.f, 6.f, ((float)bootStage_ + 0.5f) / 6.f, C_RED);
  g.text(kBootText[st], cx - 260.f, 424.f, 17.f, C_DIM);
  g.text(fmt("%d / 6", std::min(6, bootStage_ + 1)), cx + 260.f, 424.f, 17.f, C_FAINT, TextAlign::Right);
  g.text("Vulkan 1.0 コア機能のみ ・ 全論理コアを使用 ・ すべて手続き生成（外部アセットなし）", cx, 670.f, 14.f, C_FAINT, TextAlign::Center);
}

void App::drawPrepare() {
  Gui g;
  g.b = &ui_;
  g.s = uiScale_;
  g.ox = uiOx_;
  g.oy = uiOy_;
  g.W = uiW_;
  const float cx = uiW_ * 0.5f;
  const int dots = (int)(nowSeconds() * 3.0) % 4;
  g.text(std::string("準備中") + std::string((size_t)dots, '.'), cx, 270.f, 48.f, C_TEXT, TextAlign::Center);
  std::string sub = prepKind_ == PrepareKind::Gfx ? "シネマティックテスト: 都市とシミュレーションを初期化しています" : "CPUテスト: 群衆を配置しています";
  if (loadedPreset_ != presetSel_) sub = "プリセットを適用しています（レンダラーを再構築）";
  g.text(sub, cx, 346.f, 19.f, C_DIM, TextAlign::Center);
  g.text(std::string(preset(presetSel_).nameJa) + "  ―  " + preset(presetSel_).descJa, cx, 384.f, 15.f, C_FAINT, TextAlign::Center);
  if (stressTotal_ > 1) g.text(fmt("ストレステスト %d / %d 回目", stressIter_ + 1, stressTotal_), cx, 420.f, 16.f, C_AMBER, TextAlign::Center);
}

void App::drawFatal() {
  Gui g;
  g.b = &ui_;
  g.s = uiScale_;
  g.ox = uiOx_;
  g.oy = uiOy_;
  g.W = uiW_;
  const float cx = uiW_ * 0.5f;
  g.text("エラー", cx, 190.f, 44.f, C_RED, TextAlign::Center);
  wrapText(g, fatalMsg_, cx - 380.f, 262.f, 760.f, 18.f, C_TEXT, 28.f);
  g.text("戻るキー / Esc で終了", cx, 600.f, 15.f, C_FAINT, TextAlign::Center);
}

// ---------------------------------------------------------------------------------------------------------------------
// menu
void App::drawMenu() {
  Gui g;
  g.b = &ui_;
  g.s = uiScale_;
  g.ox = uiOx_;
  g.oy = uiOy_;
  g.W = uiW_;
  g.px = ptr_.x;
  g.py = ptr_.y;
  g.pressX = ptr_.pressX;
  g.pressY = ptr_.pressY;
  g.down = ptr_.down;
  g.downEdge = ptr_.downEdge;
  g.upEdge = ptr_.upEdge;
  const float W = uiW_;

  // dim the backdrop
  ui_.rectV(0, 0, ui_.width(), ui_.height(), rgba8(0, 0, 0, 120), rgba8(0, 0, 0, 170));

  // header
  g.rect(40.f, 26.f, 5.f, 80.f, C_RED);
  g.text("OUTBREAK BENCH", 62.f, 14.f, 48.f, C_TEXT);
  g.text("ゾンビ襲来 ― 都市防衛シネマティック・ベンチマーク", 64.f, 80.f, 19.f, C_DIM);
  g.text(fmt("v%s  ・  Vulkan 1.0  ・  Windows / Android", kBenchVersion), W - 40.f, 36.f, 15.f, C_FAINT, TextAlign::Right);
  g.text("全CPUコア・全GPUベンダーで同一の処理", W - 40.f, 60.f, 15.f, C_FAINT, TextAlign::Right);

  // ---- left: test selection (large cards: comfortable for fingers as well as for the mouse) --------------------------------------
  const float lx = 40.f, ly = 126.f, lw = 570.f, lh = 556.f;
  panel(g, lx, ly, lw, lh);
  g.text("テスト内容", lx + 20.f, ly + 12.f, 15.f, C_DIM);
  struct ModeRow {
    const char* title;
    const char* sub;
  };
  static const ModeRow kModes[kTestModeCount] = {
      {"総合ベンチマーク", "グラフィックス + CPU（推奨）"},
      {"グラフィックスのみ", "シネマティック描画（約2分）"},
      {"CPUのみ", "全コア群衆シミュレーション"},
      {"ストレステスト", ""},
  };
  const float gx = lx + 12.f, gw = lw - 24.f;
  const float cardW = (gw - 8.f) * 0.5f, cardH = 84.f;
  for (int i = 0; i < kTestModeCount; i++) {
    const bool sel = (int)modeSel_ == i;
    const float cx = gx + (cardW + 8.f) * (float)(i % 2), cy = ly + 36.f + (cardH + 8.f) * (float)(i / 2);
    const bool hov = g.hover(cx, cy, cardW, cardH);
    g.rect(cx, cy, cardW, cardH, sel ? rgba8(232, 68, 54, 56) : (hov ? rgba8(255, 255, 255, 20) : rgba8(255, 255, 255, 9)));
    if (sel) g.rect(cx, cy, 4.f, cardH, C_RED);
    g.text(kModes[i].title, cx + 18.f, cy + 9.f, 20.f, sel ? C_TEXT : rgba8(206, 214, 224));
    const std::string sub = i == 3 ? fmt("総合テストを %d 回連続実行し、スコアの安定性を測定", opt_.stressLoops) : std::string(kModes[i].sub);
    wrapText(g, sub, cx + 18.f, cy + 40.f, cardW - 30.f, 13.f, C_DIM, 18.f);
    if (g.clicked(cx, cy, cardW, cardH)) modeSel_ = (TestMode)i;
  }
  float y = ly + 36.f + (cardH + 8.f) * 2.f + 6.f;
  g.text("プリセット（解像度・影・群衆規模だけが変わります）", lx + 20.f, y, 15.f, C_DIM);
  y += 26.f;
  const float pw3 = (gw - 16.f) / 3.f, pH = 98.f;
  for (int i = 0; i < kPresetCount; i++) {
    const Preset& p = preset(i);
    const bool sel = presetSel_ == i;
    const float cx = gx + (pw3 + 8.f) * (float)i;
    const bool hov = g.hover(cx, y, pw3, pH);
    g.rect(cx, y, pw3, pH, sel ? rgba8(232, 68, 54, 56) : (hov ? rgba8(255, 255, 255, 20) : rgba8(255, 255, 255, 9)));
    if (sel) g.rect(cx, y, 4.f, pH, C_RED);
    g.text(p.nameEn, cx + 16.f, y + 8.f, 20.f, sel ? C_TEXT : rgba8(206, 214, 224));
    g.text(p.nameJa, cx + 16.f, y + 34.f, 13.f, C_DIM);
    g.text(fmt("%u×%u", p.render.width, p.render.height), cx + 16.f, y + 56.f, 13.f, C_DIM);
    g.text(fmt("影%u ・ 群衆%u", p.render.shadowSize, p.sim.zombieMax), cx + 16.f, y + 74.f, 12.f, C_FAINT);
    if (i == (int)PresetId::Standard) g.text("基準", cx + pw3 - 12.f, y + 10.f, 14.f, C_AMBER, TextAlign::Right);
    if (g.clicked(cx, y, pw3, pH)) presetSel_ = i;
  }
  y += pH + 14.f;
  {  // what will happen
    static const char* kModeNote[kTestModeCount] = {
        "グラフィックステスト（約2分）の後に CPU テスト（数十秒）を実行し、総合スコアを算出します。",
        "シネマティック映像を可能な限り高速に描画し、平均FPSと1%LOWからスコアを算出します。",
        "GPU を使わず、全論理コアで群衆シミュレーションを実行します（シングル → マルチ）。",
        "総合テストを繰り返し、スコアのばらつき（発熱による性能低下）を測定します。長時間かかります。",
    };
    wrapText(g, kModeNote[(int)modeSel_], lx + 20.f, y, lw - 40.f, 14.f, C_DIM, 20.f);
    y += 44.f;
    wrapText(g, preset(presetSel_).descJa, lx + 20.f, y, lw - 40.f, 13.f, C_FAINT, 18.f);
  }
  const float by = ly + lh - 72.f;
  if (button(g, lx + 20.f, by, lw - 40.f, 58.f, "スタート", true, true, 26.f) || keyEdge_ == Key::Enter || keyEdge_ == Key::Space) wantStart_ = true;

  // ---- right: system -------------------------------------------------------------------------------------------------------
  const float rx = lx + lw + 22.f, rw = W - rx - 40.f;
  panel(g, rx, ly, rw, lh);
  g.text("システム情報", rx + 20.f, ly + 14.f, 15.f, C_DIM);
  const SysInfo& si = sysInfo();
  const GpuInfo& gp = gfx_.gpu();
  std::vector<std::pair<std::string, std::string>> rows;
  std::string dev = si.deviceVendor.empty() ? si.deviceModel : (si.deviceModel.empty() ? si.deviceVendor : si.deviceVendor + " " + si.deviceModel);
  if (dev.empty()) dev = "-";
  rows.push_back({"端末 / OS", dev + "\n" + si.osName});
  std::string cpu = si.cpuBrand.empty() ? si.cpuVendor : si.cpuBrand;
  if (!si.socModel.empty()) cpu = (si.socVendor.empty() ? "" : si.socVendor + " ") + si.socModel + "\n" + cpu;
  rows.push_back({"SoC / CPU", cpu});
  std::string cores = fmt("%d 論理コア", si.logicalCores);
  if (si.physicalCores > 0) cores += fmt(" (物理 %d)", si.physicalCores);
  cores += fmt(" ・ %s ・ ワーカー %d スレッド", si.cpuArch.c_str(), jobs().threadCount());
  if (!si.clusterSummary.empty()) cores += "\n" + si.clusterSummary;
  rows.push_back({"コア構成", cores});
  rows.push_back({"メモリ", fmt("%.1f GB", (double)si.memTotalBytes / (1024.0 * 1024.0 * 1024.0))});
  rows.push_back({"GPU", gp.name + (gp.unifiedMemory ? "  (統合メモリ)" : "")});
  rows.push_back({"ドライバ / API", gp.driverString() + "\n" + gp.apiString()});
  const Preset& pc = preset(presetSel_);
  rows.push_back({"描画設定", fmt("内部 %u×%u  影 %u  表示 %u×%u", pc.render.width, pc.render.height, pc.render.shadowSize, renderer_.presentWidth(), renderer_.presentHeight())});
  float yy = ly + 42.f;
  for (const auto& kv : rows) {
    g.text(kv.first, rx + 20.f, yy, 13.f, C_FAINT);
    yy += 18.f;
    yy += wrapText(g, kv.second, rx + 20.f, yy, rw - 40.f, 16.f, C_TEXT, 21.f);
    yy += 9.f;
  }
  if (!lastSummary_.empty()) {
    g.rect(rx + 20.f, ly + lh - 62.f, rw - 40.f, 1.f, C_LINE);
    g.text("前回の結果", rx + 20.f, ly + lh - 52.f, 13.f, C_FAINT);
    g.text(lastSummary_, rx + 20.f, ly + lh - 32.f, 16.f, C_AMBER);
  }

  if (toastTime_ > 0.f && !toast_.empty()) {
    const float tw = g.tw(toast_, 17.f) + 40.f;
    g.rect(W * 0.5f - tw * 0.5f, 690.f, tw, 30.f, rgba8(232, 68, 54, 220));
    g.text(toast_, W * 0.5f, 695.f, 17.f, C_TEXT, TextAlign::Center);
  } else if (!touchInput_) {
    g.text("↑↓ テスト選択   ←→ プリセット   Enter 開始   Esc 終了", W * 0.5f, 694.f, 14.f, C_FAINT, TextAlign::Center);
  }

  // keyboard
  if (keyEdge_ == Key::Up) modeSel_ = (TestMode)(((int)modeSel_ + kTestModeCount - 1) % kTestModeCount);
  if (keyEdge_ == Key::Down) modeSel_ = (TestMode)(((int)modeSel_ + 1) % kTestModeCount);
  if (keyEdge_ == Key::Left) presetSel_ = (presetSel_ + kPresetCount - 1) % kPresetCount;
  if (keyEdge_ == Key::Right) presetSel_ = (presetSel_ + 1) % kPresetCount;
}

// ---------------------------------------------------------------------------------------------------------------------
// graphics test HUD
void App::drawGfxHud() {
  Gui g;
  g.b = &ui_;
  g.s = 1.f;  // the HUD works in window pixels
  const float pxw = ui_.width(), pxh = ui_.height();
  const float k = std::min(pxh / 720.f, pxw / 1000.f);
  float px, py, pw, ph;
  pictureRect(&px, &py, &pw, &ph);
  const float u = std::max(0.6f, k);  // pixels per unit

  if (gfxRun_.warming()) {
    ui_.rect(0, 0, pxw, pxh, rgba8(0, 0, 0, 120));
    ui_.text("準備中 ― ウォームアップ", pxw * 0.5f, pxh * 0.5f - 34.f * u, 40.f * u, C_TEXT, TextAlign::Center);
    ui_.text(std::string(preset(presetSel_).nameJa) + "  " + preset(presetSel_).descJa, pxw * 0.5f, pxh * 0.5f + 20.f * u, 16.f * u, C_DIM, TextAlign::Center);
    const float bw = 360.f * u;
    ui_.rect(pxw * 0.5f - bw * 0.5f, pxh * 0.5f + 62.f * u, bw, 5.f * u, rgba8(255, 255, 255, 40));
    ui_.rect(pxw * 0.5f - bw * 0.5f, pxh * 0.5f + 62.f * u, bw * gfxRun_.progress(), 5.f * u, C_RED);
    return;
  }
  const DirectorFrame& d = gfxRun_.direction();
  const RenderStats& st = renderer_.stats();
  const double fps = gfxRun_.fpsNow();

  // opening title card
  if (d.titleAlpha > 0.01f) {
    const float a = d.titleAlpha;
    ui_.textShadow("東都防衛線", px + pw * 0.5f, py + ph * 0.5f - 62.f * u, 84.f * u, withAlpha(C_TEXT, a), TextAlign::Center);
    ui_.textShadow("OUTBREAK  ―  都市封鎖 第一夜", px + pw * 0.5f, py + ph * 0.5f + 40.f * u, 24.f * u, withAlpha(C_DIM, a), TextAlign::Center);
  }
  // captions
  if (d.caption && d.captionAlpha > 0.01f) {
    const float a = d.captionAlpha;
    const float cy = py + ph - 108.f * u;
    ui_.textShadow(d.caption, px + pw * 0.5f, cy, 34.f * u, withAlpha(C_TEXT, a), TextAlign::Center);
    if (d.captionSub) ui_.textShadow(d.captionSub, px + pw * 0.5f, cy + 46.f * u, 17.f * u, withAlpha(C_AMBER, a * 0.9f), TextAlign::Center);
  }
  // closing card
  if (d.endAlpha > 0.01f) {
    ui_.textShadow("計測完了", px + pw * 0.5f, py + ph * 0.5f - 30.f * u, 56.f * u, withAlpha(C_TEXT, d.endAlpha), TextAlign::Center);
    ui_.textShadow("結果を集計しています…", px + pw * 0.5f, py + ph * 0.5f + 40.f * u, 20.f * u, withAlpha(C_DIM, d.endAlpha), TextAlign::Center);
  }

  // live panel
  const float hx = px + 14.f * u, hy = py + 12.f * u;
  ui_.rect(hx, hy, 262.f * u, 98.f * u, rgba8(0, 0, 0, 150));
  ui_.rect(hx, hy, 3.f * u, 98.f * u, fpsColor(fps));
  ui_.text("FPS", hx + 14.f * u, hy + 6.f * u, 13.f * u, C_DIM);
  ui_.text(fmt("%.1f", fps), hx + 14.f * u, hy + 18.f * u, 42.f * u, fpsColor(fps));
  ui_.text(fmt("平均 %.1f", gfxRun_.fpsAvgSoFar()), hx + 150.f * u, hy + 12.f * u, 16.f * u, C_TEXT);
  ui_.text(fmt("GPU %.1f ms", st.gpuValid ? st.gpuTotalMs : 0.0), hx + 150.f * u, hy + 34.f * u, 14.f * u, C_DIM);
  ui_.text(fmt("CPU %.1f ms", st.cpuCullMs + st.cpuBinMs + st.cpuUploadMs + st.cpuRecordMs), hx + 150.f * u, hy + 52.f * u, 14.f * u, C_DIM);
  ui_.text(fmt("%s  %s", preset(presetSel_).nameEn, timeText(gfxRun_.elapsed()).c_str()), hx + 14.f * u, hy + 72.f * u, 14.f * u, C_DIM);
  ui_.text(fmt("%u / %u", gfxRun_.frameIndex(), gfxRun_.totalFrames()), hx + 248.f * u, hy + 72.f * u, 14.f * u, C_FAINT, TextAlign::Right);
  if (stressTotal_ > 1) ui_.text(fmt("ストレス %d / %d", stressIter_ + 1, stressTotal_), hx, hy + 104.f * u, 14.f * u, C_AMBER);
  // progress
  ui_.rect(px, py + ph - 3.f * u, pw, 3.f * u, rgba8(255, 255, 255, 36));
  ui_.rect(px, py + ph - 3.f * u, pw * gfxRun_.progress(), 3.f * u, C_RED);
  if (gfxRun_.elapsed() > 20.0 && gfxRun_.fpsAvgSoFar() < 8.0) {
    const float cw = 640.f * u;
    ui_.rect(px + pw * 0.5f - cw * 0.5f, py + 16.f * u, cw, 54.f * u, rgba8(0, 0, 0, 190));
    ui_.text("フレームレートが非常に低く、完了まで長時間かかります", px + pw * 0.5f, py + 22.f * u, 19.f * u, C_AMBER, TextAlign::Center);
    ui_.text("戻るキー / Esc で中断し、Lite プリセットをお試しください", px + pw * 0.5f, py + 46.f * u, 15.f * u, C_DIM, TextAlign::Center);
  }
  if (nowSeconds() - runStartWall_ < 9.0) {
    const float a = (float)std::min(1.0, (9.0 - (nowSeconds() - runStartWall_)) * 0.5);
    ui_.text("戻るキー / Esc で中断", px + pw - 14.f * u, py + 14.f * u, 14.f * u, withAlpha(C_DIM, a), TextAlign::Right);
  }
}

// ---------------------------------------------------------------------------------------------------------------------
// CPU test
void App::drawCpu() {
  Gui g;
  g.b = &ui_;
  g.s = uiScale_;
  g.ox = uiOx_;
  g.oy = uiOy_;
  g.W = uiW_;
  const float W = uiW_;
  const CpuTest& t = cpuTest_;
  if (t.liveTickMs() > 0.0 && (cpuRing_.empty() || frameCounter_ % 1 == 0)) {
    cpuRing_.push_back((float)t.liveTickMs());
    if (cpuRing_.size() > 200) cpuRing_.erase(cpuRing_.begin());
  }
  g.rect(40.f, 30.f, 5.f, 60.f, C_RED);
  g.text("CPUテスト", 62.f, 24.f, 44.f, C_TEXT);
  g.text(fmt("全論理コア %d スレッドで群衆シミュレーション + アニメーション計算", jobs().threadCount()), 64.f, 76.f, 17.f, C_DIM);
  g.text(std::string(preset(presetSel_).nameJa) + fmt("  ・  群衆 %s 体", fmtInt(preset(presetSel_).cpu.zombies).c_str()), W - 40.f, 40.f, 17.f, C_DIM, TextAlign::Right);
  if (stressTotal_ > 1) g.text(fmt("ストレステスト %d / %d 回目", stressIter_ + 1, stressTotal_), W - 40.f, 66.f, 15.f, C_AMBER, TextAlign::Right);

  const float lx = 40.f, ly = 122.f;
  const float tw = W - 80.f, leftW = tw * 0.60f;
  panel(g, lx, ly, tw, 150.f);
  g.text(t.phaseName(), lx + 22.f, ly + 16.f, 22.f, C_TEXT);
  progressBar(g, lx + 22.f, ly + 56.f, leftW - 90.f, 8.f, t.progress(), C_RED);
  g.text(fmt("%.0f %%", t.progress() * 100.0), lx + leftW - 22.f, ly + 50.f, 16.f, C_DIM, TextAlign::Right);
  g.text("1ティック", lx + 22.f, ly + 86.f, 13.f, C_FAINT);
  g.text(fmt("%.1f ms", t.liveTickMs()), lx + 22.f, ly + 100.f, 34.f, C_AMBER);
  g.text("生存エージェント", lx + 190.f, ly + 86.f, 13.f, C_FAINT);
  g.text(fmtInt((long long)t.liveAgents()), lx + 190.f, ly + 100.f, 34.f, C_TEAL);
  g.text("スレッド", lx + 440.f, ly + 86.f, 13.f, C_FAINT);
  g.text(fmt("%d", t.liveThreads()), lx + 440.f, ly + 100.f, 34.f, C_TEXT);
  if (cpuRing_.size() > 3) lineChart(g, lx + leftW, ly + 8.f, tw - leftW - 10.f, 134.f, cpuRing_, C_AMBER, "ms / tick");

  // per thread load
  const std::vector<float>& busy = t.liveThreadBusy();
  const int n = (int)busy.size();
  const float by = ly + 170.f;
  panel(g, lx, by, W - 80.f, 720.f - by - 60.f);
  g.text("スレッドごとの稼働率（並列区間の実行時間 / 経過時間）", lx + 22.f, by + 12.f, 15.f, C_DIM);
  const int cols = n <= 12 ? 1 : (n <= 24 ? 2 : (n <= 48 ? 3 : 4));
  const int perCol = (n + cols - 1) / cols;
  const float areaW = W - 80.f - 44.f, areaH = 720.f - by - 60.f - 60.f;
  const float colW = areaW / (float)cols;
  const float rowH = std::min(26.f, areaH / (float)std::max(1, perCol));
  for (int i = 0; i < n; i++) {
    const int c = i / perCol, r = i % perCol;
    const float x = lx + 22.f + colW * (float)c, yy = by + 44.f + rowH * (float)r;
    g.text(fmt("T%d", i), x, yy, std::min(15.f, rowH - 4.f), C_FAINT);
    const float bw = colW - 90.f;
    progressBar(g, x + 40.f, yy + rowH * 0.2f, bw, std::max(4.f, rowH * 0.5f), busy[(size_t)i], busy[(size_t)i] > 0.8f ? C_GREEN : (busy[(size_t)i] > 0.5f ? C_AMBER : C_RED));
    g.text(fmt("%.0f%%", busy[(size_t)i] * 100.f), x + 40.f + bw + 8.f, yy, std::min(15.f, rowH - 4.f), C_DIM);
  }
  wrapText(g, "このテストはGPUを使いません。数千〜数万体のゾンビと防衛側の行動計算（流れ場・近傍探索・戦闘・パーティクル）と、全員のアニメーション"
              "姿勢計算を、ジョブシステムが全ての論理コア（高性能コアも省電力コアも）へ動的に分配します。まずシングルコア、次に全コアで同一のシナリオを実行し、結果の一致も検証します。",
           lx + 22.f, 720.f - 60.f - 82.f, W - 80.f - 44.f, 14.f, C_FAINT, 20.f);
  g.text("戻るキー / Esc で中断", W * 0.5f, 694.f, 14.f, C_FAINT, TextAlign::Center);
}

// ---------------------------------------------------------------------------------------------------------------------
// results
void App::drawResults() {
  Gui g;
  g.b = &ui_;
  g.s = uiScale_;
  g.ox = uiOx_;
  g.oy = uiOy_;
  g.W = uiW_;
  g.px = ptr_.x;
  g.py = ptr_.y;
  g.pressX = ptr_.pressX;
  g.pressY = ptr_.pressY;
  g.down = ptr_.down;
  g.downEdge = ptr_.downEdge;
  g.upEdge = ptr_.upEdge;
  const float W = uiW_;
  if (finished_.empty()) {
    g.text("結果がありません", W * 0.5f, 300.f, 30.f, C_DIM, TextAlign::Center);
    if (button(g, W * 0.5f - 120.f, 400.f, 240.f, 52.f, "メニューへ", true)) gotoMenu();
    return;
  }
  const BenchResult& r = finished_.back();
  const bool stress = finished_.size() > 1;

  g.rect(40.f, 26.f, 5.f, 52.f, C_RED);
  g.text(stress ? "ストレステスト結果" : "結果", 62.f, 20.f, 40.f, C_TEXT);
  g.text(fmt("%s  ・  %s  ・  %s", preset(presetSel_).nameJa, r.env.timestamp.c_str(), r.sys.deviceModel.empty() ? r.sys.osName.c_str() : r.sys.deviceModel.c_str()), 64.f, 72.f, 15.f, C_DIM);

  // ---- left: score card ----------------------------------------------------------------------------------------------------
  const float lx = 40.f, ly = 100.f, lw = 360.f;
  panel(g, lx, ly, lw, 300.f);
  std::string headLabel;
  int headScore = 0;
  if (r.overall > 0) {
    headLabel = "総合スコア";
    headScore = r.overall;
  } else if (r.hasGfx && r.gfx.valid) {
    headLabel = "グラフィックススコア";
    headScore = r.gfx.score;
  } else if (r.hasCpu && r.cpu.valid) {
    headLabel = "CPUスコア（マルチコア）";
    headScore = r.cpu.scoreMulti;
  } else {
    headLabel = "スコアなし";
  }
  g.text(headLabel, lx + 22.f, ly + 14.f, 17.f, C_DIM);
  g.text(headScore > 0 ? fmtInt(headScore) : std::string("―"), lx + 22.f, ly + 36.f, 78.f, headScore > 0 ? C_TEXT : C_FAINT);
  float sy = ly + 150.f;
  auto sub = [&](const char* label, int v, u32 c) {
    g.text(label, lx + 22.f, sy + 7.f, 16.f, C_DIM);
    g.text(v > 0 ? fmtInt(v) : std::string("―"), lx + lw - 22.f, sy, 28.f, v > 0 ? c : C_FAINT, TextAlign::Right);
    g.rect(lx + 22.f, sy + 38.f, lw - 44.f, 1.f, C_LINE);
    sy += 46.f;
  };
  sub("グラフィックス", r.hasGfx && r.gfx.valid ? r.gfx.score : 0, C_AMBER);
  sub("CPU マルチコア", r.hasCpu && r.cpu.valid ? r.cpu.scoreMulti : 0, C_TEAL);
  sub("CPU シングルコア", r.hasCpu && r.cpu.valid ? r.cpu.scoreSingle : 0, C_TEAL);

  // system / notes
  const float sy2 = ly + 312.f;
  panel(g, lx, sy2, lw, 720.f - sy2 - 88.f);
  float yy = sy2 + 12.f;
  yy += wrapText(g, "GPU: " + r.env.gpuName, lx + 18.f, yy, lw - 36.f, 14.f, C_TEXT, 19.f);
  yy += wrapText(g, "CPU: " + (r.sys.cpuBrand.empty() ? r.sys.cpuVendor : r.sys.cpuBrand) + fmt(" ・ %d スレッド", r.env.threads), lx + 18.f, yy, lw - 36.f, 14.f, C_TEXT, 19.f);
  yy += wrapText(g, fmt("内部 %u×%u ・ 表示 %u×%u ・ %s", r.env.internalW, r.env.internalH, r.env.windowW, r.env.windowH, r.env.presentMode == "offscreen" ? "オフスクリーン" : "ウィンドウ"), lx + 18.f, yy, lw - 36.f, 13.f, C_DIM, 18.f);
  {
    // notes: shrink when there are many, and never run into the saved-file line below
    const float noteLimit = 720.f - 88.f - 32.f;
    auto notesHeight = [&](float size, float lh) {
      float h = 0.f;
      for (const std::string& n : r.env.notes) h += wrapText(g, "・" + n, 0.f, 0.f, lw - 36.f, size, C_AMBER, lh, false) + 4.f;
      return h;
    };
    float size = 13.f, lh = 18.f;
    if (yy + notesHeight(size, lh) > noteLimit) {
      size = 11.5f;
      lh = 15.5f;
    }
    size_t shown = 0;
    for (const std::string& n : r.env.notes) {
      const float h = wrapText(g, "・" + n, 0.f, 0.f, lw - 36.f, size, C_AMBER, lh, false);
      if (yy + 4.f + h > noteLimit) break;
      yy += wrapText(g, "・" + n, lx + 18.f, yy + 4.f, lw - 36.f, size, C_AMBER, lh) + 4.f;
      shown++;
    }
    if (shown < r.env.notes.size()) g.text(fmt("…ほか %zu 件（保存した結果ファイルを参照）", r.env.notes.size() - shown), lx + 18.f, noteLimit + 2.f, 11.f, C_FAINT);
  }
  if (!lastFile_.empty()) {
    std::string f = lastFile_;
    const size_t slash = f.find_last_of("/\\");
    if (slash != std::string::npos) f = f.substr(slash + 1);
    g.text("保存: " + f, lx + 18.f, 720.f - 88.f - 24.f, 12.f, C_FAINT);
  }

  // ---- right: details ---------------------------------------------------------------------------------------------------------
  const float rx = lx + lw + 22.f, rw = W - rx - 40.f;
  float ry = ly;
  if (stress) {
    panel(g, rx, ry, rw, 300.f);
    g.text("各回のスコア", rx + 20.f, ry + 12.f, 15.f, C_DIM);
    int mn = 1 << 30, mx = 0;
    double sum = 0;
    // headline score of one run: combined, else the graphics score, else the CPU score (partial runs)
    auto runScore = [](const BenchResult& b) {
      if (b.overall > 0) return b.overall;
      if (b.hasGfx && b.gfx.valid) return b.gfx.score;
      return b.hasCpu && b.cpu.valid ? b.cpu.scoreMulti : 0;
    };
    for (const BenchResult& b : finished_) {
      const int sc = runScore(b);
      mn = std::min(mn, sc);
      mx = std::max(mx, sc);
      sum += sc;
    }
    float ty = ry + 38.f;
    const size_t shown = std::min<size_t>(finished_.size(), 10);
    for (size_t i = finished_.size() - shown; i < finished_.size(); i++) {
      const BenchResult& b = finished_[i];
      const int sc = runScore(b);
      g.text(fmt("#%zu", i + 1), rx + 20.f, ty, 15.f, C_FAINT);
      g.text(fmtInt(sc), rx + 90.f, ty - 2.f, 18.f, C_TEXT);
      g.text(fmt("GFX %d  CPU %d  平均 %.1f fps", b.gfx.score, b.cpu.scoreMulti, b.gfx.avgFps), rx + 200.f, ty, 15.f, C_DIM);
      ty += 25.f;
    }
    const double stab = mx > 0 ? 100.0 * (double)mn / (double)mx : 0.0;
    g.text(fmt("安定性 %.1f %%   最高 %s   最低 %s   平均 %s", stab, fmtInt(mx).c_str(), fmtInt(mn).c_str(), fmtInt((long long)(sum / (double)finished_.size())).c_str()), rx + 20.f, ry + 300.f - 30.f,
           17.f, stab >= 90.0 ? C_GREEN : (stab >= 80.0 ? C_AMBER : C_RED));
    ry += 312.f;
  } else if (r.hasGfx) {
    const GfxResult& gr = r.gfx;
    panel(g, rx, ry, rw, 280.f);
    g.text("フレームレートの推移（シネマティックテスト全体）", rx + 20.f, ry + 12.f, 15.f, C_DIM);
    lineChart(g, rx + 14.f, ry + 36.f, rw - 28.f, 134.f, gr.fpsChart, C_AMBER, "FPS");
    const float sx = rx + 20.f;
    float cx = sx;
    const float cw = (rw - 40.f) / 6.f;
    auto stat = [&](const char* l, double v, const char* f) {
      g.text(l, cx, ry + 178.f, 12.f, C_FAINT);
      g.text(fmt(f, v), cx, ry + 193.f, 22.f, C_TEXT);
      cx += cw;
    };
    stat("平均", gr.avgFps, "%.1f");
    stat("中央値", gr.medianFps, "%.1f");
    stat("1% LOW", gr.p1LowFps, "%.1f");
    stat("0.1% LOW", gr.p01LowFps, "%.1f");
    stat("最小", gr.minFps, "%.1f");
    stat("最大フレーム時間 ms", gr.maxFrameMs, "%.1f");
    std::string bound = std::string(gr.boundBy) == "GPU" ? "GPU律速" : (std::string(gr.boundBy) == "CPU" ? "CPU律速" : "同期待ち/混在");
    g.text(fmt("%s  ・  GPU %.1f ms / CPU(sim %.1f + 構築 %.1f + 記録 %.1f) ms  ・  描画 %.0f  三角形 %.2fM  光源 %.0f", bound.c_str(), gr.msGpu, gr.msSim, gr.msLists, gr.msRender, gr.drawCalls, gr.trianglesM, gr.lights), rx + 20.f, ry + 232.f,
           13.f, C_DIM);
    g.text(fmt("%u フレーム / %.1f 秒  ・  シム検証値 %016llx", gr.frames, gr.seconds, (unsigned long long)gr.checksum), rx + 20.f, ry + 254.f, 12.f, C_FAINT);
    ry += 290.f;
  }

  // shots
  if (!stress && r.hasGfx && r.gfx.shotCount > 0) {
    const float ph = r.hasCpu ? 158.f : 300.f;
    panel(g, rx, ry, rw, ph);
    g.text("ショット別 平均FPS（1%LOW）", rx + 20.f, ry + 10.f, 14.f, C_DIM);
    const int rows = (r.gfx.shotCount + 1) / 2;
    const float rowH = std::min(24.f, (ph - 38.f) / (float)rows);
    for (int i = 0; i < r.gfx.shotCount; i++) {
      const int c = i / rows, rr = i % rows;
      const float x = rx + 20.f + (rw - 40.f) * 0.5f * (float)c, yv = ry + 34.f + rowH * (float)rr;
      g.text(fmt("%d", i + 1), x, yv, 13.f, C_FAINT);
      g.text(Director::shotInfo(i).nameJa, x + 22.f, yv, 14.f, C_TEXT);
      if (r.gfx.shots[i].frames == 0) {
        g.text("―", x + (rw - 40.f) * 0.5f - 90.f, yv, 14.f, C_FAINT, TextAlign::Right);
        continue;
      }
      g.text(fmt("%.1f", r.gfx.shots[i].avgFps), x + (rw - 40.f) * 0.5f - 90.f, yv, 14.f, fpsColor(r.gfx.shots[i].avgFps), TextAlign::Right);
      g.text(fmt("(%.1f)", r.gfx.shots[i].lowFps), x + (rw - 40.f) * 0.5f - 24.f, yv, 13.f, C_FAINT, TextAlign::Right);
    }
    ry += ph + 10.f;
  }
  if (!stress && r.hasCpu) {
    const CpuResult& c = r.cpu;
    const float ph = std::max(120.f, 700.f - ry);
    panel(g, rx, ry, rw, ph);
    g.text("CPUテスト", rx + 20.f, ry + 10.f, 14.f, C_DIM);
    g.text(fmt("マルチ %.2f Mエージェント更新/秒 (%d スレッド)  ・  シングル %.2f M/秒", c.throughputMulti / 1e6, c.threads, c.throughputSingle / 1e6), rx + 20.f, ry + 32.f, 15.f, C_TEXT);
    g.text(fmt("スケーリング %.2f ×（効率 %.0f %%）  ・  並列稼働率 %.0f %%  ・  結果の一致 %s", c.scaling, c.efficiency * 100.0, c.utilisation * 100.0, c.deterministic ? "OK" : "不一致"), rx + 20.f, ry + 56.f, 14.f,
           c.deterministic ? C_DIM : C_AMBER);
    const int n = (int)c.threadBusy.size();
    const float bx = rx + 20.f, bw = rw - 40.f;
    const float cellW = std::min(26.f, bw / (float)std::max(1, n));
    for (int i = 0; i < n; i++) {
      const float v = c.threadBusy[(size_t)i];
      const float x = bx + cellW * (float)i;
      g.rect(x + 1.f, ry + ph - 44.f, cellW - 2.f, 26.f, rgba8(255, 255, 255, 24));
      g.rect(x + 1.f, ry + ph - 44.f + 26.f * (1.f - v), cellW - 2.f, 26.f * v, v > 0.8f ? C_GREEN : (v > 0.5f ? C_AMBER : C_RED));
    }
    g.text("スレッド稼働率", bx, ry + ph - 62.f, 12.f, C_FAINT);
  }

  // ---- buttons ---------------------------------------------------------------------------------------------------------------------
  const float byy = 720.f - 70.f;
  if (button(g, lx, byy, 176.f, 48.f, "もう一度", true) || keyEdge_ == Key::Enter) {
    startTests();
    return;
  }
  if (button(g, lx + 190.f, byy, 176.f, 48.f, "メニューへ", false)) {
    gotoMenu();
    return;
  }
  // copy / share / print the summary: top right corner, level with the title
  if (exportFn_) {
    const float ex = W - 40.f - 176.f, ey = 26.f;
    if (button(g, ex, ey, 176.f, 44.f, exportLabel_, false)) {
      exportFn_(summaryText(finished_.back()));
      toast_ = "結果の概要を書き出しました";
      toastTime_ = 3.f;
    }
    if (toastTime_ > 0.f && !toast_.empty()) g.text(toast_, ex + 176.f, ey + 49.f, 14.f, C_AMBER, TextAlign::Right);
  }
}

void App::drawBackdropDim(float a) { ui_.rect(0, 0, ui_.width(), ui_.height(), rgba8(0, 0, 0, (u32)(255.f * a))); }

}  // namespace ob
