"""Glitch Grid skin v2: white line-art on black with a cyan/pink colour-split glitch, after the user's
MPC-touch GUI asset sheets, branded with the user's cyan/pink Glitch Grid logo.

python3 make_skin2.py <logo.jpg> <out dir>
Writes bg_main, bg_lanes, bg_lane1..14 (1280x628), knob_uni / knob_bi (90x90 x 127 frames),
toggle_on/off (64x32), seg2_on/off (120x56, SDK 1.2 segment size)."""
import math, os, random, sys
import cairocffi as cairo
import numpy as np
from PIL import Image, ImageChops, ImageFilter

LOGO, OUT = sys.argv[1], sys.argv[2]
os.makedirs(OUT, exist_ok=True)
W, H = 1280, 628
CYAN = (0.20, 0.92, 1.00)
PINK = (1.00, 0.24, 0.86)
WHITE = (0.94, 0.96, 1.00)
BG = (0.016, 0.016, 0.03)
X = [23, 343, 663, 983]; Y = [45, 196, 346, 497]; CW, CH = 278, 107       # the SDK's 4x4 control cells
MONO = "DejaVu Sans Mono"; COND = "DejaVu Sans Condensed"

LANES = ["Looper A", "Looper B", "Grain", "Ring", "Vinyl", "Spectrum", "Tonalizer", "Crush", "Filter",
         "Phaser", "Modulation", "Delay", "Reverb", "Level"]
LANE_HINT = "SOUND  /  STEPS: SRC · HITS · BLOCK · ROTATE"


# ---------- helpers ----------
def surface(w, h):
    s = cairo.ImageSurface(cairo.FORMAT_ARGB32, w, h)
    return s, cairo.Context(s)


def to_pil(s):
    w, h = s.get_width(), s.get_height()
    a = np.frombuffer(s.get_data(), np.uint8).reshape(h, s.get_stride() // 4, 4)[:, :w]
    b, g, r, al = a[..., 0], a[..., 1], a[..., 2], a[..., 3]
    rgba = np.dstack([r, g, b, al]).astype(np.float32)
    alpha = np.maximum(rgba[..., 3:4], 1) / 255.0
    rgba[..., :3] = np.clip(rgba[..., :3] / alpha, 0, 255)          # un-premultiply
    return Image.fromarray(rgba.astype(np.uint8), "RGBA")


def rrect(c, x, y, w, h, r):
    c.new_sub_path()
    c.arc(x + w - r, y + r, r, -math.pi / 2, 0); c.arc(x + w - r, y + h - r, r, 0, math.pi / 2)
    c.arc(x + r, y + h - r, r, math.pi / 2, math.pi); c.arc(x + r, y + r, r, math.pi, 3 * math.pi / 2)
    c.close_path()


def split(img, dx=3, cyan=CYAN, pink=PINK, keep=0.95):
    """Colour-split glitch: cyan and pink copies of the bright line work, offset left and right, behind the original."""
    src = img.convert("RGBA"); a = np.asarray(src).astype(np.float32)
    lum = a[..., :3].max(axis=2) / 255.0
    mask = (a[..., 3] / 255.0) * np.clip((lum - 0.35) / 0.4, 0, 1)        # only bright strokes fringe
    fr = np.zeros_like(a)
    for col, o in ((cyan, -dx), (pink, dx)):
        m = np.roll(mask, o, axis=1) * 0.8
        for k in range(3): fr[..., k] = np.maximum(fr[..., k], m * col[k] * 255)
        fr[..., 3] = np.maximum(fr[..., 3], m * 255)
    out = Image.fromarray(np.clip(fr, 0, 255).astype(np.uint8), "RGBA")
    out.alpha_composite(src)
    return out


def text(c, s, x, y, size, col=WHITE, font=MONO, bold=True, alpha=1.0, anchor="l"):
    if any(ord(ch) > 0x2000 for ch in s): font = "Noto Sans CJK JP"
    c.select_font_face(font, cairo.FONT_SLANT_NORMAL, cairo.FONT_WEIGHT_BOLD if bold else cairo.FONT_WEIGHT_NORMAL)
    c.set_font_size(size)
    ext = c.text_extents(s)
    if anchor == "r": x -= ext[4]
    if anchor == "c": x -= ext[4] / 2
    c.set_source_rgba(*col, alpha); c.move_to(x, y); c.show_text(s)
    return ext[4]


# ---------- logo pieces ----------
logo = Image.open(LOGO).convert("RGB")
CUBE = logo.crop((262, 130, 812, 668))
WORD = logo.crop((205, 668, 830, 768))


def screen_paste(base, img, xy, size, alpha=1.0, feather=0.12):
    """Screen-blend a logo crop: its navy background is pulled down to black first and the edges fade out,
    so only the neon glow lands on the skin."""
    im = img.resize(size, Image.LANCZOS)
    a = np.asarray(im).astype(np.float32)
    a = np.clip((a - 38) * (255.0 / (255 - 38)), 0, 255)                 # levels: navy -> black
    h, w = a.shape[:2]
    fy = np.clip(np.minimum(np.arange(h), np.arange(h)[::-1]) / (h * feather), 0, 1)
    fx = np.clip(np.minimum(np.arange(w), np.arange(w)[::-1]) / (w * feather), 0, 1)
    a *= (fy[:, None] * fx[None, :])[..., None] * alpha
    im = Image.fromarray(a.astype(np.uint8))
    region = base.crop((xy[0], xy[1], xy[0] + size[0], xy[1] + size[1])).convert("RGB")
    base.paste(ImageChops.screen(region, im), xy)


# ---------- background ----------
def base_bg(seed):
    rnd = random.Random(seed)
    s, c = surface(W, H)
    c.set_source_rgb(*BG); c.paint()
    # fine grid and scanlines
    c.set_line_width(1)
    for x in range(0, W, 32):
        c.set_source_rgba(1, 1, 1, 0.035); c.move_to(x + .5, 40); c.line_to(x + .5, H); c.stroke()
    for y in range(40, H, 32):
        c.set_source_rgba(1, 1, 1, 0.035); c.move_to(0, y + .5); c.line_to(W, y + .5); c.stroke()
    for y in range(0, H, 3):
        c.set_source_rgba(0, 0, 0, 0.22); c.rectangle(0, y, W, 1); c.fill()
    # header bar
    c.set_source_rgba(0, 0, 0, 0.9); c.rectangle(0, 0, W, 40); c.fill()
    c.set_source_rgba(*WHITE, 0.9); c.set_line_width(1.5); c.move_to(0, 40.5); c.line_to(W, 40.5); c.stroke()
    c.set_source_rgba(*CYAN, 0.6); c.move_to(0, 42.5); c.line_to(W * 0.62, 42.5); c.stroke()
    c.set_source_rgba(*PINK, 0.6); c.move_to(W * 0.38, 38.5); c.line_to(W, 38.5); c.stroke()
    # glitch smear bars in the gutters
    for _ in range(18):
        y = rnd.choice([g for g in range(44, H - 4) if all(not (yy - 2 <= g <= yy + CH + 2) for yy in Y)] or [44])
        x = rnd.randint(0, W - 200); w = rnd.randint(60, 340); h = rnd.choice([1, 1, 2, 3])
        col = rnd.choice([WHITE, CYAN, PINK])
        c.set_source_rgba(*col, rnd.uniform(0.12, 0.4)); c.rectangle(x, y, w, h); c.fill()
    return s, c


def cell(c, i, accent=CYAN, empty=False):
    x, y = X[i % 4], Y[i // 4]
    # panel: dark fill, white line frame, corner ticks, a small LED row — line-art like the asset sheets
    c.set_source_rgba(0, 0, 0, 0.72); rrect(c, x, y, CW, CH, 6); c.fill()
    c.set_line_width(1.4); c.set_source_rgba(*WHITE, 0.55 if not empty else 0.18); rrect(c, x + .5, y + .5, CW - 1, CH - 1, 6); c.stroke()
    c.set_source_rgba(*accent, 0.35 if not empty else 0.12); c.set_line_width(1)
    rrect(c, x - 1.5, y - 0.5, CW + 1, CH + 1, 7); c.stroke()
    if empty: return
    t = 9
    c.set_source_rgba(*WHITE, 0.9); c.set_line_width(2)
    for (cx, cy, dx, dy) in ((x, y, 1, 1), (x + CW, y, -1, 1), (x, y + CH, 1, -1), (x + CW, y + CH, -1, -1)):
        c.move_to(cx + dx * 2, cy + dy * (t + 2)); c.line_to(cx + dx * 2, cy + dy * 2); c.line_to(cx + dx * (t + 2), cy + dy * 2); c.stroke()
    for k in range(4):
        c.set_source_rgba(*(accent if k == 0 else WHITE), 0.75 if k == 0 else 0.18)
        c.rectangle(x + CW - 46 + k * 10, y + CH - 12, 6, 3); c.fill()


def header(c, title, sub, hint, accent):
    n = text(c, title, 62, 28, 22, WHITE, MONO)
    text(c, sub, 62 + n + 14, 28, 14, accent, MONO, bold=False, alpha=0.9)
    text(c, hint, W - 18, 26, 13, WHITE, MONO, bold=False, alpha=0.7, anchor="r")


def glyph(c, k, cx, cy, r, col):
    """Line icon per lane (1-based), drawn in the empty cells of each lane page."""
    c.set_line_width(3); c.set_source_rgba(*col, 1)
    if k in (1, 2):                                   # loopers: circular arrows
        c.arc(cx, cy, r, 0.3, 2 * math.pi - 0.3); c.stroke()
        c.move_to(cx + r * math.cos(-0.3) - 8, cy + r * math.sin(-0.3) - 9); c.line_to(cx + r * math.cos(-0.3), cy + r * math.sin(-0.3)); c.line_to(cx + r * math.cos(-0.3) + 9, cy + r * math.sin(-0.3) - 6); c.stroke()
        text(c, "A" if k == 1 else "B", cx, cy + 9, 26, col, MONO, anchor="c")
    elif k == 3:                                      # grain: scattered dots
        rnd = random.Random(3)
        for _ in range(38):
            a = rnd.uniform(0, 2 * math.pi); d = r * math.sqrt(rnd.random())
            c.arc(cx + d * math.cos(a), cy + d * math.sin(a), rnd.choice([2, 3, 4]), 0, 2 * math.pi); c.fill()
    elif k == 4:                                      # ring: concentric rings
        for rr in (r, r * 0.66, r * 0.33): c.arc(cx, cy, rr, 0, 2 * math.pi); c.stroke()
    elif k == 5:                                      # vinyl
        c.arc(cx, cy, r, 0, 2 * math.pi); c.stroke(); c.set_line_width(1.2)
        for rr in range(int(r * 0.45), int(r), 6): c.arc(cx, cy, rr, 0.2, 2.6); c.stroke()
        c.set_line_width(3); c.arc(cx, cy, r * 0.2, 0, 2 * math.pi); c.stroke()
    elif k == 6:                                      # spectrum bars
        hs = [0.4, 0.7, 1.0, 0.8, 0.55, 0.9, 0.35, 0.6]
        for i, h in enumerate(hs): c.rectangle(cx - r + i * (2 * r / 8) + 2, cy + r * 0.8 - h * 1.6 * r, 2 * r / 8 - 5, h * 1.6 * r); c.stroke()
    elif k == 7:                                      # tonalizer: comb / keys
        for i in range(7): c.rectangle(cx - r + i * (2 * r / 7), cy - r * 0.7, 2 * r / 7 - 3, r * 1.4); c.stroke()
    elif k == 8:                                      # crush: pixel stairs
        s = r / 3
        for i in range(6): c.rectangle(cx - r + i * s, cy + r * 0.8 - (i % 4 + 1) * s, s, (i % 4 + 1) * s); c.stroke()
    elif k == 9:                                      # filter curve
        c.move_to(cx - r, cy - r * 0.3); c.line_to(cx + r * 0.1, cy - r * 0.3)
        c.curve_to(cx + r * 0.4, cy - r * 0.3, cx + r * 0.45, cy - r * 0.8, cx + r * 0.55, cy - r * 0.3)
        c.curve_to(cx + r * 0.65, cy + r * 0.3, cx + r * 0.8, cy + r * 0.7, cx + r, cy + r * 0.8); c.stroke()
    elif k in (10, 11):                               # phaser / modulation: waves
        for j in range(2 if k == 10 else 1):
            c.move_to(cx - r, cy)
            for t in range(0, 101):
                xx = cx - r + 2 * r * t / 100; ph = j * 1.2
                c.line_to(xx, cy + math.sin(t / 100 * 4 * math.pi + ph) * r * (0.5 if k == 11 else 0.35) * (1 if k == 11 else (1 - t / 140)))
            c.stroke()
    elif k == 12:                                     # delay: echoes
        for i in range(4):
            c.set_source_rgba(*col, 1 - i * 0.22); c.rectangle(cx - r + i * r * 0.5, cy - r * 0.5 + i * 6, r * 0.32, r - i * 12); c.stroke()
    elif k == 13:                                     # reverb: arcs
        for i in range(4): c.arc(cx - r * 0.7, cy, r * 0.4 + i * r * 0.36, -0.9, 0.9); c.stroke()
    elif k == 14:                                     # level meter
        for i in range(8): c.rectangle(cx - r * 0.35, cy + r * 0.85 - (i + 1) * r * 0.21, r * 0.7, r * 0.15); c.stroke() if i > 5 else c.fill()


def save_bg(s, path, extra=None):
    img = to_pil(s).convert("RGB")
    if extra: extra(img)
    img.save(path)


def page_bg(name, title, sub, hint, used, accent, art):
    s, c = base_bg(hash(name) & 0xffff)
    for i in range(16):
        if i < used: cell(c, i, accent)
    header(c, title, sub, hint, accent)
    art(c, s)
    s.flush()
    return s


def logo_corner(img):
    screen_paste(img, CUBE, (12, 1), (42, 40), 1.0, feather=0.05)


# MAIN: 11 controls, cells 11-15 hold the logo
def main_art(c, s):
    pass


def finish_main(img):
    logo_corner(img)
    x0, y0 = X[3], Y[2]; screen_paste(img, CUBE, (x0 + 40, y0 - 6), (210, 205), 1.0)
    screen_paste(img, WORD, (X[0] + 30, Y[3] + 10), (560, 90), 1.0, feather=0.03)
    d = Image.new("RGB", img.size); dr = Image.new("L", img.size, 0)


ACC = [CYAN if i % 2 == 0 else PINK for i in range(14)]


def build():
    # MAIN
    s = page_bg("main", "GLITCH GRID", "グリッチ", "MAIN  ·  PATTERN  ·  CLOCK", 11, CYAN, main_art)
    save_bg(s, os.path.join(OUT, "bg_main.png"), finish_main)
    # LANES (14 toggles)
    def lanes_art(c, s):
        for i in range(14):
            x, y = X[i % 4], Y[i // 4]
            text(c, f"{i + 1:02d}", x + CW - 16, y + 30, 18, ACC[i], MONO, alpha=0.9, anchor="r")
            text(c, LANES[i].upper(), x + CW - 16, y + 52, 12, WHITE, MONO, bold=False, alpha=0.55, anchor="r")
    s = page_bg("lanes", "LANES", "ON / OFF", "TAP A LANE TO BYPASS IT", 14, PINK, lanes_art)
    def fin_lanes(img):
        logo_corner(img); screen_paste(img, CUBE, (X[2] + 30, Y[3] - 4), (120, 116), 0.9); screen_paste(img, WORD, (X[2] + 160, Y[3] + 30), (380, 61), 0.95, feather=0.03)
    save_bg(s, os.path.join(OUT, "bg_lanes.png"), fin_lanes)
    # LANE pages: 13 controls; cells 13-15 hold the lane's icon and name
    for k in range(1, 15):
        acc = ACC[k - 1]
        def art(c, s, k=k, acc=acc):
            gx, gy = X[1] + CW / 2 + 40, Y[3] + CH / 2
            sub, cc = surface(W, H)
            glyph(cc, k, 140, 140, 44, WHITE)
            g = split(to_pil(sub), dx=3)
            gs = cairo.ImageSurface.create_for_data(bytearray(np.asarray(g.convert("RGBA"))[..., [2, 1, 0, 3]].tobytes()), cairo.FORMAT_ARGB32, W, H)
            c.set_source_surface(gs, gx - 140, gy - 140); c.paint()
            text(c, f"{k:02d}", X[2] + 20, Y[3] + 52, 40, acc, MONO)
            text(c, LANES[k - 1].upper(), X[2] + 20, Y[3] + 88, 26, WHITE, MONO)
        s = page_bg(f"lane{k}", f"{k:02d} {LANES[k - 1].upper()}", "", LANE_HINT, 13, acc, art)
        def fin(img):
            logo_corner(img); screen_paste(img, CUBE, (X[3] + 150, Y[3] + 4), (100, 97), 0.85)
        save_bg(s, os.path.join(OUT, f"bg_lane{k}.png"), fin)


# ---------- knobs ----------
def knob_strip(bipolar):
    N, S = 127, 90
    strip = Image.new("RGBA", (S, S * N))
    for f in range(N):
        v = f / (N - 1)
        s, c = surface(S, S); cx = cy = S / 2
        a0, a1 = math.radians(135), math.radians(405)
        # tick ring
        for t in range(25):
            a = a0 + (a1 - a0) * t / 24; r1, r2 = 41, 44 if t % 6 == 0 else 42.5
            c.set_source_rgba(*WHITE, 0.5); c.set_line_width(1.2)
            c.move_to(cx + r1 * math.cos(a), cy + r1 * math.sin(a)); c.line_to(cx + r2 * math.cos(a), cy + r2 * math.sin(a)); c.stroke()
        # track
        c.set_line_width(4); c.set_source_rgba(1, 1, 1, 0.12); c.arc(cx, cy, 36, a0, a1); c.stroke()
        # value arc: cyan -> pink gradient
        av = a0 + (a1 - a0) * v
        g = cairo.LinearGradient(0, S, S, 0); g.add_color_stop_rgba(0, *CYAN, 1); g.add_color_stop_rgba(1, *PINK, 1)
        c.set_source(g); c.set_line_width(4.5)
        if bipolar:
            mid = (a0 + a1) / 2
            if av >= mid: c.arc(cx, cy, 36, mid, av)
            else: c.arc(cx, cy, 36, av, mid)
        else:
            c.arc(cx, cy, 36, a0, max(av, a0 + 0.001))
        c.stroke()
        # body: black disc, white line rim, inner ring
        c.set_source_rgba(0.03, 0.03, 0.05, 1); c.arc(cx, cy, 29, 0, 2 * math.pi); c.fill()
        c.set_source_rgba(*WHITE, 0.95); c.set_line_width(2); c.arc(cx, cy, 29, 0, 2 * math.pi); c.stroke()
        c.set_source_rgba(*WHITE, 0.25); c.set_line_width(1); c.arc(cx, cy, 22, 0, 2 * math.pi); c.stroke()
        # pointer
        c.set_source_rgba(*WHITE, 1); c.set_line_width(3); c.set_line_cap(cairo.LINE_CAP_ROUND)
        c.move_to(cx + 9 * math.cos(av), cy + 9 * math.sin(av)); c.line_to(cx + 26 * math.cos(av), cy + 26 * math.sin(av)); c.stroke()
        s.flush()
        strip.paste(split(to_pil(s), dx=1, keep=1.0), (0, f * S))
    return strip


def toggle(on):
    s, c = surface(64, 32)
    rrect(c, 2, 4, 60, 24, 12)
    if on:
        g = cairo.LinearGradient(0, 0, 64, 0); g.add_color_stop_rgba(0, *CYAN, 0.9); g.add_color_stop_rgba(1, *PINK, 0.9)
        c.set_source(g); c.fill_preserve()
    c.set_source_rgba(*WHITE, 0.95 if on else 0.6); c.set_line_width(2); c.stroke()
    kx = 46 if on else 18
    c.set_source_rgba(*(WHITE if on else (0.05, 0.05, 0.08)), 1); c.arc(kx, 16, 8, 0, 2 * math.pi); c.fill_preserve()
    c.set_source_rgba(*WHITE, 1); c.set_line_width(2); c.stroke()
    s.flush(); return split(to_pil(s), dx=1, keep=1.0)


def seg(on):
    s, c = surface(120, 56)
    rrect(c, 2, 4, 116, 48, 8)
    if on: c.set_source_rgba(*PINK, 0.85); c.fill_preserve()
    c.set_source_rgba(*WHITE, 0.95 if on else 0.55); c.set_line_width(2); c.stroke()
    s.flush(); return split(to_pil(s), dx=1, keep=1.0)


if __name__ == "__main__":
    build()
    knob_strip(False).save(os.path.join(OUT, "knob_uni.png"))
    knob_strip(True).save(os.path.join(OUT, "knob_bi.png"))
    toggle(True).save(os.path.join(OUT, "toggle_on.png")); toggle(False).save(os.path.join(OUT, "toggle_off.png"))
    seg(True).save(os.path.join(OUT, "seg2_on.png")); seg(False).save(os.path.join(OUT, "seg2_off.png"))
    print("done")
