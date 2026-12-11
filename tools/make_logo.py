#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""A title logo from e3d's own 5x7 font: rounded strokes (diagonals joined), a vertical
gradient, a highlight, a dark rim and a coloured glow, as an RGBA PNG for make_sprite.py.

  python tools/make_logo.py SKYRIFT -o logo.png --cell 6 --top FFFFFF --bottom 78E6FF --glow 00C8FF --italic 0.18
  python tools/make_sprite.py logo.png -o game/skyrift/logo.h --format rgba

--cell is the size of one font pixel in the result (6: about 270 x 66 for 7 letters).
Needs Pillow.
"""
import argparse
import os
import re
from PIL import Image, ImageFilter, ImageChops

src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "e3d", "src", "e3d_render.c"), encoding="utf-8").read()
chars = re.search(r'font_chars\[\] = "([^"]*)"', src).group(1)
body = src[src.find("font5x7[][7] = {"):]
body = body[:body.find("};")]
rows = [[int(v, 0) for v in re.findall(r"0x[0-9A-Fa-f]+|\d+", g)] for g in re.findall(r"\{([^}]*)\}", body)]
font = dict(zip(chars, rows))

def logo(text, cell, top, bottom, glow, out, italic=0.0):
    S = 4                                 # supersampling
    c = cell * S
    w = (len(text) * 6 - 1) * c + 2 * 6 * c
    h = 7 * c + 2 * 6 * c
    mask = Image.new("L", (w, h), 0)
    px = mask.load()
    for i, ch in enumerate(text):
        g = font.get(ch.upper())
        if not g:
            continue
        for r in range(7):
            for k in range(5):
                if g[r] & (0x10 >> k):
                    x0 = 6 * c + (i * 6 + k) * c + int((6 - r) * c * italic)
                    y0 = 6 * c + r * c
                    for y in range(y0, y0 + c):
                        for x in range(x0, x0 + c):
                            px[x, y] = 255
    # join diagonal neighbours with a stroke as wide as a block
    from PIL import ImageDraw
    d = ImageDraw.Draw(mask)
    for i, ch in enumerate(text):
        g = font.get(ch.upper())
        if not g:
            continue
        on = lambda r, k: 0 <= r < 7 and 0 <= k < 5 and g[r] & (0x10 >> k)
        def ctr(r, k):
            return (6 * c + (i * 6 + k) * c + int((6 - r) * c * italic) + c / 2, 6 * c + r * c + c / 2)
        for r in range(7):
            for k in range(5):
                for dk in (-1, 1):
                    if on(r, k) and on(r + 1, k + dk) and not on(r, k + dk) and not on(r + 1, k):
                        d.line([ctr(r, k), ctr(r + 1, k + dk)], fill=255, width=int(c * 0.95))
    # round the blocks: blur and threshold
    m = mask.filter(ImageFilter.GaussianBlur(c * 0.3)).point(lambda v: 255 if v > 115 else 0)
    rim = m.filter(ImageFilter.MaxFilter(2 * (S * 1) + 1))          # a 1-pixel dark rim
    halo = m.filter(ImageFilter.MaxFilter(2 * S + 1)).filter(ImageFilter.GaussianBlur(c * 1.0))
    # gradient fill
    grad = Image.new("RGB", (w, h))
    gp = grad.load()
    y0, y1 = 6 * c, 13 * c
    for y in range(h):
        t = min(1, max(0, (y - y0) / max(1, y1 - y0)))
        col = tuple(int(top[j] + (bottom[j] - top[j]) * t) for j in range(3))
        for x in range(w):
            gp[x, y] = col
    img = Image.new("RGBA", (w, h), glow + (0,))
    # glow, then the dark rim, then the letters
    glow_a = halo.point(lambda v: int(v * 0.85))
    img.paste(Image.new("RGBA", (w, h), glow + (255,)), (0, 0), glow_a)
    img.paste(Image.new("RGBA", (w, h), (10, 12, 24, 255)), (0, 0), rim)
    img.paste(Image.merge("RGBA", (*grad.split(), m)), (0, 0), m)
    # a highlight line across the upper third
    hl = Image.new("L", (w, h), 0)
    hp = hl.load()
    for y in range(y0 + c // 2, y0 + c // 2 + S):
        for x in range(w):
            hp[x, y] = 120
    img.paste(Image.new("RGBA", (w, h), (255, 255, 255, 255)), (0, 0), ImageChops.multiply(hl, m))
    img = img.resize((w // S, h // S), Image.LANCZOS)
    bb = img.getchannel("A").point(lambda v: 255 if v > 6 else 0).getbbox()
    img.crop(bb).save(out)
    print(out, img.crop(bb).size)

def rgb(h):
    h = h.lstrip("#")
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description="a title logo from e3d's font")
    ap.add_argument("text")
    ap.add_argument("-o", "--out", required=True)
    ap.add_argument("--cell", type=int, default=6)
    ap.add_argument("--top", default="FFFFFF")
    ap.add_argument("--bottom", default="78E6FF")
    ap.add_argument("--glow", default="00C8FF")
    ap.add_argument("--italic", type=float, default=0.0)
    a = ap.parse_args()
    logo(a.text, a.cell, rgb(a.top), rgb(a.bottom), rgb(a.glow), a.out, a.italic)
