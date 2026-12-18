#!/usr/bin/env python3
"""Generates the application icon (Windows .ico and Android launcher PNGs). Requires Pillow.

usage: python3 tools/gen_icon.py
"""
import math
import os

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def draw_symbol(size, background=True, margin=0.0):
    """Red crosshair ring with a biohazard-like trefoil of three arcs on a dark rounded square."""
    ss = 4
    s = size * ss
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if background:
        d.rounded_rectangle([0, 0, s - 1, s - 1], radius=int(s * 0.22), fill=(14, 18, 24, 255))
        # faint dusk glow at the bottom (the city on fire)
        glow = Image.new("RGBA", (s, s), (0, 0, 0, 0))
        gd = ImageDraw.Draw(glow)
        for i in range(60):
            t = i / 59.0
            gd.ellipse([s * (0.1 - 0.2 * t), s * (0.62 + 0.30 * t), s * (0.9 + 0.2 * t), s * (1.6)], outline=(255, 120, 40, int(5 * (1 - t))))
        im = Image.alpha_composite(im, glow)
        d = ImageDraw.Draw(im)
    c = s / 2.0
    r = s * (0.5 - 0.19 - margin)
    red = (232, 68, 54, 255)
    white = (238, 241, 245, 255)
    w = max(2, int(s * 0.045))
    # outer ring
    d.ellipse([c - r, c - r, c + r, c + r], outline=red, width=w)
    # trefoil: three arcs around the centre
    for k in range(3):
        a0 = -90 + 120 * k
        rr = r * 0.62
        cx = c + math.cos(math.radians(a0 + 60)) * rr * 0.0
        d.arc([c - rr, c - rr, c + rr, c + rr], a0 + 12, a0 + 108, fill=white, width=int(w * 1.35))
        # small blob at the end of each arc
        for ang in (a0 + 12, a0 + 108):
            x = c + math.cos(math.radians(ang)) * rr
            y = c + math.sin(math.radians(ang)) * rr
            d.ellipse([x - w * 0.9, y - w * 0.9, x + w * 0.9, y + w * 0.9], fill=white)
    d.ellipse([c - w * 1.4, c - w * 1.4, c + w * 1.4, c + w * 1.4], fill=red)
    # crosshair ticks
    t0, t1 = r * 1.07, r * 1.34
    for ang in (0, 90, 180, 270):
        ca, sa = math.cos(math.radians(ang)), math.sin(math.radians(ang))
        d.line([c + ca * t0, c + sa * t0, c + ca * t1, c + sa * t1], fill=white, width=w)
    return im.resize((size, size), Image.LANCZOS)


def main():
    assets = os.path.join(ROOT, "assets")
    os.makedirs(assets, exist_ok=True)
    base = draw_symbol(256)
    base.save(os.path.join(assets, "app.ico"), format="ICO", sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
    base.save(os.path.join(assets, "icon_256.png"))

    res = os.path.join(ROOT, "android", "app", "src", "main", "res")
    legacy = {"mdpi": 48, "hdpi": 72, "xhdpi": 96, "xxhdpi": 144, "xxxhdpi": 192}
    adaptive = {"mdpi": 108, "hdpi": 162, "xhdpi": 216, "xxhdpi": 324, "xxxhdpi": 432}
    for dens, px in legacy.items():
        d = os.path.join(res, "mipmap-" + dens)
        os.makedirs(d, exist_ok=True)
        draw_symbol(px).save(os.path.join(d, "ic_launcher.png"))
    for dens, px in adaptive.items():
        d = os.path.join(res, "mipmap-" + dens)
        os.makedirs(d, exist_ok=True)
        # foreground: symbol without background, kept inside the central 66 dp safe zone (of 108 dp)
        fg = Image.new("RGBA", (px, px), (0, 0, 0, 0))
        sym = draw_symbol(int(px * 0.62), background=False)
        fg.alpha_composite(sym, ((px - sym.width) // 2, (px - sym.height) // 2))
        fg.save(os.path.join(d, "ic_launcher_foreground.png"))
    print("icons written")


if __name__ == "__main__":
    main()
