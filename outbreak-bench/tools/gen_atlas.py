#!/usr/bin/env python3
"""Bake the UI font atlas and the shop-sign atlas into src/gen/atlas_data.{h,cpp}.

Both atlases are rendered from Noto Sans CJK JP (SIL Open Font License 1.1), which is used only at build time of
the generated files; the benchmark itself embeds the resulting PNG images. The generated files are committed, so a
normal build does not need Python, Pillow or the font. Run:  python3 tools/gen_atlas.py

Character coverage: ASCII, all hiragana/katakana, plus every non-ASCII character found in src/**/*.cpp|h and in the
sign list below (so new UI strings are picked up automatically).
"""
import io, os, re, sys, glob, struct, zlib
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONT = os.environ.get("OB_FONT", "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc")
OUT_DIR = os.path.join(ROOT, "src", "gen")

# ---------------------------------------------------------------------------------------------------------
# signs: (text, kind, colour index, flicker).  kind: h = wide 4:1, w = very wide 8:1, v = tall 1:5, s = square, b = billboard 4:1 large
SIGNS = [
    ("ラーメン", "h", 2, 0), ("居酒屋", "h", 7, 1), ("カラオケ", "h", 6, 1), ("ドラッグストア", "w", 3, 0), ("薬局", "h", 4, 0),
    ("コンビニ", "h", 4, 0), ("ゲームセンター", "w", 6, 1), ("パチンコ", "h", 1, 1), ("マッサージ", "h", 3, 0), ("焼肉", "h", 2, 0),
    ("寿司", "h", 1, 0), ("うどん", "h", 7, 0), ("珈琲", "h", 7, 0), ("喫茶", "h", 1, 0), ("ホテル", "h", 6, 1), ("銀行", "h", 4, 0),
    ("書店", "h", 3, 0), ("百円ショップ", "w", 1, 0), ("家電", "h", 3, 0), ("格安", "h", 2, 1), ("営業中", "h", 2, 1), ("24時間営業", "w", 4, 0),
    ("本日セール", "w", 2, 1), ("新装開店", "h", 7, 1), ("歯科", "h", 3, 0), ("不動産", "h", 4, 0), ("スーパー", "h", 4, 0), ("美容室", "h", 6, 0),
    ("クリニック", "h", 3, 0), ("駐車場", "h", 3, 0), ("ビジネスホテル", "w", 0, 0), ("中華料理", "h", 2, 0), ("お好み焼き", "w", 7, 0),
    ("とんかつ", "h", 1, 0), ("牛丼", "h", 7, 0), ("回転寿司", "h", 2, 1), ("麻雀", "h", 4, 1), ("漫画喫茶", "h", 3, 0), ("ネットカフェ", "w", 3, 0),
    ("TOKYO CENTRAL", "w", 0, 0), ("SALE", "h", 2, 1), ("OPEN", "h", 4, 1), ("BAR", "h", 6, 1), ("CAFE", "h", 7, 0), ("HOTEL", "h", 6, 0),
    ("NEON CITY", "w", 3, 1), ("DRUG", "h", 4, 0), ("KARAOKE", "w", 6, 1), ("RAMEN", "h", 2, 0), ("24H", "h", 4, 0),
    ("居酒屋", "v", 7, 1), ("スナック", "v", 6, 1), ("ラーメン", "v", 2, 0), ("焼鳥", "v", 7, 0), ("割烹", "v", 1, 0), ("カラオケ", "v", 6, 1),
    ("薬", "v", 4, 0), ("酒", "v", 7, 0), ("麺", "v", 2, 0), ("寿司", "v", 1, 0), ("ホテル", "v", 6, 0), ("歯科", "v", 3, 0), ("美容室", "v", 6, 0),
    ("BAR", "v", 6, 1), ("CLUB", "v", 3, 1),
    ("避難所", "h", 4, 0), ("自衛隊", "h", 4, 0), ("災害対策本部", "w", 0, 0), ("立入禁止", "h", 2, 1), ("検問所", "h", 1, 0), ("自警団", "h", 1, 0),
    ("KEEP OUT", "h", 2, 1), ("警戒", "h", 2, 1), ("閉鎖中", "h", 2, 0), ("通行止め", "h", 2, 1),
    ("東都", "s", 3, 0), ("中央", "s", 1, 0), ("東都中央駅", "w", 0, 0), ("第三交差点", "w", 0, 0), ("国道", "s", 4, 0), ("P", "s", 3, 0),
    ("新世界", "b", 6, 1), ("NEO TOKYO", "b", 3, 1), ("東都ビジョン", "b", 3, 0), ("セール", "b", 2, 1), ("ようこそ東都へ", "b", 1, 0),
    ("安全第一", "h", 4, 0),
]
SIGN_BG_ONLY = []

UI_EXTRA = "0123456789.,:;!?%/\\-+*=<>()[]{}_'\"@#&$|~^`"


def collect_chars():
    chars = set(chr(c) for c in range(32, 127))
    for c in range(0x3041, 0x3097):
        chars.add(chr(c))
    for c in range(0x30a1, 0x30fd):
        chars.add(chr(c))
    chars.update("ー・、。「」『』（）：！？％×～…→←↑↓●■□◆◇▲▼★☆")
    for path in glob.glob(os.path.join(ROOT, "src", "**", "*.*"), recursive=True):
        if not path.endswith((".cpp", ".h", ".hpp", ".java")) or "/gen/" in path:
            continue
        with open(path, encoding="utf-8", errors="ignore") as f:
            for ch in f.read():
                if ord(ch) > 127:
                    chars.add(ch)
    for t, *_ in SIGNS:
        chars.update(t)
    chars.discard("\u3000")
    return sorted(chars)


def encode_png(img):
    buf = io.BytesIO()
    img.save(buf, format="PNG", optimize=True)
    return buf.getvalue()


def bake_font(chars, size=40):
    font = ImageFont.truetype(FONT, size, index=0)
    ascent, descent = font.getmetrics()
    W = H = 1024
    atlas = Image.new("L", (W, H), 0)
    d = ImageDraw.Draw(atlas)
    pad = 2
    x = y = pad
    row_h = 0
    # white block for solid rectangles
    d.rectangle([x, y, x + 5, y + 5], fill=255)
    white = (x + 2, y + 2)
    x += 8
    row_h = 8
    table = []
    for ch in chars:
        bbox = font.getbbox(ch, anchor="ls")  # relative to baseline origin
        adv = font.getlength(ch)
        gw = max(1, bbox[2] - bbox[0])
        gh = max(1, bbox[3] - bbox[1])
        if ch == " ":
            table.append((ord(ch), 0, 0, 0, 0, 0, 0, round(adv * 16)))
            continue
        if x + gw + pad > W:
            x = pad
            y += row_h + pad
            row_h = 0
        if y + gh + pad > H:
            raise SystemExit("font atlas overflow (%d glyphs)" % len(chars))
        d.text((x - bbox[0], y - bbox[1]), ch, font=font, fill=255, anchor="ls")
        table.append((ord(ch), x, y, gw, gh, bbox[0], bbox[1], round(adv * 16)))
        x += gw + pad
        row_h = max(row_h, gh)
    return atlas, table, white, ascent, descent


def fit_text(text, box_w, box_h, vertical, font_path):
    # largest font size such that the text fits the box (with margin)
    lo, hi = 8, 400
    best = 8
    margin = 0.78
    while lo <= hi:
        mid = (lo + hi) // 2
        f = ImageFont.truetype(font_path, mid, index=0)
        if vertical:
            w = max(f.getlength(c) for c in text)
            h = sum(mid * 1.0 for _ in text)
        else:
            w = f.getlength(text)
            h = mid * 1.2
        if w <= box_w * margin and h <= box_h * margin:
            best = mid
            lo = mid + 1
        else:
            hi = mid - 1
    return best


KIND_SIZE = {"h": (384, 96), "w": (512, 64), "v": (80, 320), "s": (192, 192), "b": (768, 192)}


def bake_signs():
    W, H = 2048, 2304
    atlas = Image.new("LA", (W, H), (0, 0))
    px = atlas.load()
    pad = 4
    x = y = pad
    row_h = 0
    table = []
    for text, kind, col, flick in sorted(SIGNS, key=lambda e: -KIND_SIZE[e[1]][1]):
        bw, bh = KIND_SIZE[kind]
        if x + bw + pad > W:
            x = pad
            y += row_h + pad
            row_h = 0
        if y + bh + pad > H:
            raise SystemExit("sign atlas overflow")
        tile_t = Image.new("L", (bw, bh), 0)  # text
        tile_b = Image.new("L", (bw, bh), 0)  # border
        dt = ImageDraw.Draw(tile_t)
        db = ImageDraw.Draw(tile_b)
        vertical = kind == "v"
        size = fit_text(text, bw, bh, vertical, FONT)
        f = ImageFont.truetype(FONT, size, index=0)
        if vertical:
            total = len(text) * size * 1.0
            cy = (bh - total) / 2
            for c in text:
                cw = f.getlength(c)
                dt.text(((bw - cw) / 2, cy), c, font=f, fill=255)
                cy += size * 1.0
        else:
            tw = f.getlength(text)
            bb = f.getbbox(text)
            th = bb[3] - bb[1]
            dt.text(((bw - tw) / 2, (bh - th) / 2 - bb[1]), text, font=f, fill=255)
        t = max(4, min(bw, bh) // 22)
        db.rectangle([0, 0, bw - 1, bh - 1], outline=255, width=t)
        db.rectangle([t * 2, t * 2, bw - 1 - t * 2, bh - 1 - t * 2], outline=255, width=max(1, t // 2))
        # soft anti-aliased downsample is already provided by the font renderer
        pt, pb = tile_t.load(), tile_b.load()
        for j in range(bh):
            for i in range(bw):
                px[x + i, y + j] = (pt[i, j], pb[i, j])
        table.append((text, kind, col, flick, x, y, bw, bh))
        x += bw + pad
        row_h = max(row_h, bh)
    return atlas, table, (W, H)


def c_bytes(name, data):
    out = ["const unsigned char %s[] = {" % name]
    line = []
    for i, b in enumerate(data):
        line.append("%d" % b)
        if len(line) == 32:
            out.append("  " + ",".join(line) + ",")
            line = []
    if line:
        out.append("  " + ",".join(line) + ",")
    out.append("};")
    return "\n".join(out)


def cstr(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def main():
    if not os.path.exists(FONT):
        sys.exit("font not found: " + FONT)
    os.makedirs(OUT_DIR, exist_ok=True)
    chars = collect_chars()
    font_img, table, white, ascent, descent = bake_font(chars)
    sign_img, signs, (sw, sh) = bake_signs()
    font_png = encode_png(font_img)
    sign_png = encode_png(sign_img)
    with open(os.path.join(OUT_DIR, "atlas_data.h"), "w") as h:
        h.write("// GENERATED by tools/gen_atlas.py - do not edit.\n#pragma once\n#include <cstddef>\n#include <cstdint>\n\nnamespace ob {\n\n")
        h.write("struct GlyphRec { uint32_t cp; uint16_t x, y, w, h; int16_t xoff, yoff; uint16_t adv16; };\n")
        h.write("struct SignRec { const char* text; char kind; uint8_t colour; uint8_t flicker; uint16_t x, y, w, h; };\n\n")
        h.write("extern const unsigned char kFontPng[];\nextern const size_t kFontPngSize;\n")
        h.write("extern const GlyphRec kGlyphs[];\nextern const size_t kGlyphCount;\n")
        h.write("constexpr int kFontPx = 40;\nconstexpr int kFontAscent = %d;\nconstexpr int kFontDescent = %d;\n" % (ascent, descent))
        h.write("constexpr int kFontAtlasW = 1024, kFontAtlasH = 1024;\nconstexpr int kFontWhiteX = %d, kFontWhiteY = %d;\n\n" % white)
        h.write("extern const unsigned char kSignPng[];\nextern const size_t kSignPngSize;\n")
        h.write("extern const SignRec kSigns[];\nextern const size_t kSignCount;\n")
        h.write("constexpr int kSignAtlasW = %d, kSignAtlasH = %d;\n\n}  // namespace ob\n" % (sw, sh))
    with open(os.path.join(OUT_DIR, "atlas_data.cpp"), "w") as c:
        c.write("// GENERATED by tools/gen_atlas.py - do not edit.\n#include \"gen/atlas_data.h\"\n\nnamespace ob {\n\n")
        c.write(c_bytes("kFontPng", font_png) + "\n")
        c.write("const size_t kFontPngSize = %d;\n\n" % len(font_png))
        c.write("const GlyphRec kGlyphs[] = {\n")
        for cp, x, y, w, h, xo, yo, adv in sorted(table):
            c.write("  {%d,%d,%d,%d,%d,%d,%d,%d},\n" % (cp, x, y, w, h, xo, yo, adv))
        c.write("};\nconst size_t kGlyphCount = %d;\n\n" % len(table))
        c.write(c_bytes("kSignPng", sign_png) + "\n")
        c.write("const size_t kSignPngSize = %d;\n\n" % len(sign_png))
        c.write("const SignRec kSigns[] = {\n")
        for text, kind, col, flick, x, y, w, h in signs:
            c.write("  {%s,'%s',%d,%d,%d,%d,%d,%d},\n" % (cstr(text), kind, col, flick, x, y, w, h))
        c.write("};\nconst size_t kSignCount = %d;\n\n}  // namespace ob\n" % len(signs))
    # debug previews
    prev = os.environ.get("OB_ATLAS_PREVIEW")
    if prev:
        font_img.save(os.path.join(prev, "font.png"))
        r, g = sign_img.split()
        Image.merge("RGB", (r, g, Image.new("L", sign_img.size, 0))).save(os.path.join(prev, "signs.png"))
    print("font: %d glyphs, %d bytes png; signs: %d, %d bytes png" % (len(table), len(font_png), len(signs), len(sign_png)))


if __name__ == "__main__":
    main()
