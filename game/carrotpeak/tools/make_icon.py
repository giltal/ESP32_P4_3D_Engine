"""Carrot Peak icon: the rabbit in ski goggles and a red scarf, a carrot, snowy peaks behind.
Drawn at 4x and scaled down to 88x88 -> ../icon.png (python make_icon.py [preview.png]). Needs Pillow."""
import math
import os
import sys
from PIL import Image, ImageDraw

S = 352
K = S / 88.0


def P(x, y):
    return (x * K, y * K)


def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(len(a)))


def ellipse(d, cx, cy, rx, ry, fill, angle=0.0, n=64):
    a = math.radians(angle)
    pts = []
    for i in range(n):
        t = 2 * math.pi * i / n
        x, y = math.cos(t) * rx, math.sin(t) * ry
        pts.append(P(cx + x * math.cos(a) - y * math.sin(a), cy + x * math.sin(a) + y * math.cos(a)))
    d.polygon(pts, fill=fill)


img = Image.new('RGBA', (S, S))
d = ImageDraw.Draw(img)
# sky
for y in range(S):
    v = y / K
    d.line([(0, y), (S, y)], fill=lerp((40, 110, 210), (190, 228, 255), min(1, v / 50)) + (255,))
# mountains with snow caps
peaks = [(-6, 52), (12, 24), (26, 44), (40, 18), (58, 42), (72, 22), (94, 50)]
d.polygon([P(x, y) for x, y in peaks] + [P(94, 60), P(-6, 60)], fill=(110, 136, 184, 255))
for (x0, y0), (x1, y1), (x2, y2) in zip(peaks, peaks[1:], peaks[2:]):
    if y1 < y0 and y1 < y2:
        k = 0.32
        d.polygon([P(x1, y1), P(x1 + (x2 - x1) * k, y1 + (y2 - y1) * k), P(x1, y1 + 7),
                   P(x1 + (x0 - x1) * k, y1 + (y0 - y1) * k)], fill=(246, 250, 255, 255))
# the slope
d.polygon([P(-2, 56), P(90, 50), P(90, 90), P(-2, 90)], fill=(236, 244, 252, 255))
d.polygon([P(-2, 70), P(90, 62), P(90, 66), P(-2, 76)], fill=(210, 224, 244, 255))

fur, fur_d, pink = (244, 234, 220, 255), (214, 198, 180, 255), (255, 150, 176, 255)
# ears
for cx, ang in ((32, -14), (56, 14)):
    ellipse(d, cx, 22, 7.5, 19, fur_d, ang)
    ellipse(d, cx, 22, 6.5, 18, fur, ang)
    ellipse(d, cx + (1 if ang < 0 else -1), 24, 3.4, 13, pink, ang)
# scarf
d.rounded_rectangle([P(22, 70), P(66, 82)], radius=4 * K, fill=(224, 50, 44, 255))
d.rectangle([P(50, 74), P(58, 90)], fill=(200, 36, 34, 255))
d.line([P(24, 76), P(64, 76)], fill=(255, 196, 40, 255), width=int(2 * K))
# head
ellipse(d, 44, 54, 19.5, 17.5, fur_d)
ellipse(d, 44, 53.5, 18.5, 16.5, fur)
# goggles on the forehead
d.rounded_rectangle([P(25, 39), P(63, 46)], radius=3 * K, fill=(40, 50, 70, 255))
for gx in (34, 54):
    d.rounded_rectangle([P(gx - 8, 37.5), P(gx + 8, 47)], radius=4 * K, fill=(30, 40, 60, 255))
    d.rounded_rectangle([P(gx - 6.5, 39), P(gx + 6.5, 45.5)], radius=3 * K, fill=(40, 200, 255, 255))
    d.polygon([P(gx - 5, 40), P(gx - 1, 40), P(gx - 4.5, 44.5)], fill=(200, 245, 255, 255))
# eyes, muzzle, nose
for ex in (36, 52):
    ellipse(d, ex, 53, 2.6, 3.2, (24, 20, 30, 255))
    ellipse(d, ex + 0.9, 51.8, 0.9, 0.9, (255, 255, 255, 255))
ellipse(d, 40, 61, 5, 4, (255, 250, 244, 255))
ellipse(d, 48, 61, 5, 4, (255, 250, 244, 255))
d.polygon([P(41.6, 57.5), P(46.4, 57.5), P(44, 60.3)], fill=(240, 110, 140, 255))
ellipse(d, 30, 59, 3, 2, (255, 190, 200, 160))
ellipse(d, 58, 59, 3, 2, (255, 190, 200, 160))
# the carrot, held up in front
cx0, cy0, cx1, cy1 = 62, 86, 82, 58
ang = math.atan2(cy1 - cy0, cx1 - cx0)
nx, ny = -math.sin(ang), math.cos(ang)
w = 5.5
d.polygon([P(cx1 + nx * w, cy1 + ny * w), P(cx1 - nx * w, cy1 - ny * w), P(cx0, cy0)], fill=(255, 128, 20, 255))
d.polygon([P(cx1 + nx * w, cy1 + ny * w), P(cx1, cy1), P(cx0, cy0)], fill=(230, 100, 10, 255))
for t in (0.3, 0.55, 0.78):
    x, y = cx0 + (cx1 - cx0) * t, cy0 + (cy1 - cy0) * t
    ww = w * t
    d.line([P(x + nx * ww * 0.7, y + ny * ww * 0.7), P(x, y)], fill=(200, 84, 10, 255), width=int(0.9 * K))
for a, l in ((-70, 11), (-40, 12), (-10, 10)):
    r = math.radians(a)
    d.line([P(cx1, cy1), P(cx1 + math.cos(r) * l * 0.6, cy1 + math.sin(r) * l)], fill=(60, 180, 60, 255), width=int(3 * K))

out = img.resize((88, 88), Image.LANCZOS)
here = os.path.dirname(os.path.abspath(__file__))
out.save(os.path.join(here, '..', 'icon.png'))
if len(sys.argv) > 1:
    img.save(sys.argv[1])
