"""Space Karting icon: a flying kart from behind, bursting through a neon hoop down a canyon at dusk.
Drawn at 4x and scaled down to 88x88 -> ../icon.png (python make_icon.py [preview.png])."""
import math, os, sys
from PIL import Image, ImageDraw, ImageFilter

S = 352
K = S / 88.0

def P(x, y): return (x * K, y * K)

def lerp(a, b, t): return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(len(a)))

def hsv(h):
    h = h % 1.0; i = int(h * 6); f = h * 6 - i
    q, t = 1 - f, f
    r, g, b = [(1, t, 0), (q, 1, 0), (0, 1, t), (0, q, 1), (t, 0, 1), (1, 0, q)][i % 6]
    return (int(r * 255), int(g * 255), int(b * 255), 255)

img = Image.new('RGBA', (S, S))
d = ImageDraw.Draw(img)
# sky: deep violet -> magenta -> orange at the horizon (y 40)
top, mid, hz = (18, 8, 48), (120, 30, 120), (255, 140, 70)
for y in range(S):
    v = y / K
    c = lerp(top, mid, v / 26) if v < 26 else lerp(mid, hz, min(1, (v - 26) / 14)) if v < 40 else lerp((70, 24, 60), (30, 10, 30), min(1, (v - 40) / 48))
    d.line([(0, y), (S, y)], fill=c + (255,))
# stars
import random
random.seed(7)
for _ in range(22):
    x, y = random.uniform(0, 88), random.uniform(0, 24)
    r = random.choice([0.25, 0.3, 0.45])
    d.ellipse([P(x - r, y - r), P(x + r, y + r)], fill=(255, 240, 255, random.randint(120, 255)))
# canyon walls converging on the vanishing point (44, 40)
vp = (44, 40)
d.polygon([P(0, 6), P(30, 30), P(38, 40), P(38, 44), P(0, 88)], fill=(92, 30, 70, 255))
d.polygon([P(0, 6), P(30, 30), P(33, 36), P(0, 30)], fill=(150, 50, 90, 255))
d.polygon([P(88, 10), P(58, 31), P(50, 40), P(50, 44), P(88, 88)], fill=(70, 22, 60, 255))
d.polygon([P(88, 10), P(58, 31), P(54, 36), P(88, 36)], fill=(120, 40, 84, 255))
# floor
d.polygon([P(38, 44), P(50, 44), P(88, 88), P(0, 88)], fill=(46, 14, 44, 255))
# neon edge strips along the walls (cyan), glowing
glow = Image.new('RGBA', (S, S), (0, 0, 0, 0))
g = ImageDraw.Draw(glow)
for w, a in ((5, 90), (2.2, 255)):
    g.line([P(0, 70), P(38, 43)], fill=(60, 240, 255, a), width=int(w * K))
    g.line([P(88, 70), P(50, 43)], fill=(60, 240, 255, a), width=int(w * K))
# far hoops down the canyon (small), then the big one the kart flies through
def hoop(cx, cy, rx, ry, th, h0, blur):
    lay = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    l = ImageDraw.Draw(lay)
    n = 48
    for i in range(n):
        a0, a1 = 2 * math.pi * i / n, 2 * math.pi * (i + 1.05) / n
        pts = [P(cx + math.cos(a0) * rx, cy + math.sin(a0) * ry), P(cx + math.cos(a1) * rx, cy + math.sin(a1) * ry)]
        l.line(pts, fill=hsv(h0 + i / n), width=max(1, int(th * K)))
    gl = lay.filter(ImageFilter.GaussianBlur(blur * K))
    return gl, lay
for cx, cy, r in ((44.5, 39, 2.2), (44, 37.5, 4.5)):
    gl, lay = hoop(cx, cy, r, r * 1.05, 0.7, 0.1, 0.8)
    glow.alpha_composite(gl); glow.alpha_composite(lay)
img.alpha_composite(glow.filter(ImageFilter.GaussianBlur(1.2 * K)))
img.alpha_composite(glow)
# speed streaks
for x0, y0, ln, a in ((6, 60, 14, 150), (12, 74, 18, 120), (80, 58, 12, 150), (74, 76, 16, 120), (20, 52, 8, 100), (68, 50, 8, 100)):
    dx, dy = vp[0] - x0, vp[1] - y0
    m = math.hypot(dx, dy)
    d.line([P(x0, y0), P(x0 + dx / m * ln, y0 + dy / m * ln)], fill=(255, 230, 255, a), width=int(0.8 * K))
# the big hoop: back half behind the kart
big = (44, 50, 35, 30)
back = Image.new('RGBA', (S, S), (0, 0, 0, 0))
front = Image.new('RGBA', (S, S), (0, 0, 0, 0))
n = 64
for i in range(n):
    a0, a1 = 2 * math.pi * i / n, 2 * math.pi * (i + 1.1) / n
    pts = [P(big[0] + math.cos(a0) * big[2], big[1] + math.sin(a0) * big[3]),
           P(big[0] + math.cos(a1) * big[2], big[1] + math.sin(a1) * big[3])]
    tgt = ImageDraw.Draw(front if math.sin(a0) > 0.15 else back)
    tgt.line(pts, fill=hsv(0.85 + i / n), width=int(3.6 * K))
img.alpha_composite(back.filter(ImageFilter.GaussianBlur(2.2 * K)))
img.alpha_composite(back)
# the kart from behind, banking a little: drawn level then rotated
kart = Image.new('RGBA', (S, S), (0, 0, 0, 0))
k = ImageDraw.Draw(kart)
cx, cy = 44, 56
# exhaust flames (behind = toward the viewer: big glowing discs)
fl = Image.new('RGBA', (S, S), (0, 0, 0, 0))
f = ImageDraw.Draw(fl)
for sx in (-13, 13):
    f.ellipse([P(cx + sx - 6, cy + 4 - 6), P(cx + sx + 6, cy + 4 + 6)], fill=(60, 200, 255, 200))
    f.ellipse([P(cx + sx - 3.4, cy + 4 - 3.4), P(cx + sx + 3.4, cy + 4 + 3.4)], fill=(230, 250, 255, 255))
# side pods
for sx in (-13, 13):
    k.rounded_rectangle([P(cx + sx - 5.5, cy - 3), P(cx + sx + 5.5, cy + 8)], radius=3 * K, fill=(232, 232, 238, 255))
    k.rounded_rectangle([P(cx + sx - 5.5, cy + 3.5), P(cx + sx + 5.5, cy + 8)], radius=2 * K, fill=(170, 172, 186, 255))
    k.ellipse([P(cx + sx - 3.6, cy + 0.4), P(cx + sx + 3.6, cy + 7.6)], fill=(40, 40, 52, 255))
# wing / body linking the pods
k.polygon([P(cx - 10, cy - 1), P(cx + 10, cy - 1), P(cx + 8, cy + 5), P(cx - 8, cy + 5)], fill=(255, 120, 20, 255))
k.polygon([P(cx - 8, cy + 2), P(cx + 8, cy + 2), P(cx + 8, cy + 5), P(cx - 8, cy + 5)], fill=(200, 80, 10, 255))
# body + cockpit
k.polygon([P(cx - 7, cy - 6), P(cx + 7, cy - 6), P(cx + 9, cy + 3), P(cx - 9, cy + 3)], fill=(255, 140, 30, 255))
k.polygon([P(cx - 7, cy - 6), P(cx + 7, cy - 6), P(cx + 6, cy - 4), P(cx - 6, cy - 4)], fill=(255, 196, 110, 255))
k.rectangle([P(cx - 6, cy - 1), P(cx + 6, cy + 0.6)], fill=(40, 30, 40, 255))
# tail fin
k.polygon([P(cx - 0.9, cy - 6), P(cx + 0.9, cy - 6), P(cx + 0.6, cy - 18), P(cx - 0.3, cy - 18)], fill=(255, 120, 20, 255))
# helmet
k.ellipse([P(cx - 4.6, cy - 14), P(cx + 4.6, cy - 4.4)], fill=(250, 250, 255, 255))
k.ellipse([P(cx - 3.4, cy - 12.6), P(cx + 1.4, cy - 8.4)], fill=(255, 255, 255, 255))
k.chord([P(cx - 4.6, cy - 12), P(cx + 4.6, cy - 6.4)], 0, 180, fill=(255, 120, 20, 255))
kart = Image.alpha_composite(fl.filter(ImageFilter.GaussianBlur(2.4 * K)), kart)
kart = Image.alpha_composite(kart, fl.filter(ImageFilter.GaussianBlur(0.6 * K)))
kart = kart.rotate(9, center=P(cx, cy), resample=Image.BICUBIC)
KS = 1.32
big_k = kart.resize((int(S * KS), int(S * KS)), Image.LANCZOS)
kart = Image.new('RGBA', (S, S), (0, 0, 0, 0))
kart.paste(big_k, (int(cx * K - cx * K * KS), int(cy * K - cy * K * KS)))
# drop shadow / glow under the kart
sh = Image.new('RGBA', (S, S), (0, 0, 0, 0))
ImageDraw.Draw(sh).ellipse([P(cx - 20, cy + 14), P(cx + 20, cy + 20)], fill=(0, 0, 0, 120))
img.alpha_composite(sh.filter(ImageFilter.GaussianBlur(2 * K)))
img.alpha_composite(kart)
# the big hoop: front half over the kart
img.alpha_composite(front.filter(ImageFilter.GaussianBlur(2.2 * K)))
img.alpha_composite(front)
# a bonus gem up ahead, top right
def gem(cx, cy, r):
    cols = [(255, 60, 200), (60, 230, 255), (255, 210, 60), (108, 255, 122)]
    gl = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(gl).ellipse([P(cx - r * 1.6, cy - r * 1.6), P(cx + r * 1.6, cy + r * 1.6)], fill=(255, 180, 255, 140))
    img.alpha_composite(gl.filter(ImageFilter.GaussianBlur(r * 0.6 * K)))
    top, bot = (cx, cy - r * 1.35), (cx, cy + r * 1.35)
    mid = [(cx - r, cy), (cx - r * 0.35, cy + r * 0.12), (cx + r * 0.35, cy + r * 0.12), (cx + r, cy)]
    for i in range(3):
        d.polygon([P(*top), P(*mid[i]), P(*mid[i + 1])], fill=lerp(cols[i], (255, 255, 255), 0.25) + (255,))
        d.polygon([P(*bot), P(*mid[i]), P(*mid[i + 1])], fill=lerp(cols[(i + 1) % 4], (0, 0, 0), 0.35) + (255,))
    d.ellipse([P(cx - r * 1.25, cy - r * 0.35), P(cx + r * 1.25, cy + r * 0.35)], outline=(255, 255, 255, 230), width=int(0.6 * K))
d = ImageDraw.Draw(img)
gem(70, 20, 5)
out = img.resize((88, 88), Image.LANCZOS)
here = os.path.dirname(os.path.abspath(__file__))
out.save(os.path.join(here, '..', 'icon.png'))
if len(sys.argv) > 1:
    prev = Image.new('RGBA', (88 * 4 + 88 + 20, 88 * 4), (30, 30, 30, 255))
    prev.paste(img, (0, 0))
    prev.paste(out, (S + 10, 0))
    prev.save(sys.argv[1])
