"""Glitch Grid step-grid pages: the Effectrix-style block grid on the MPC touch screen.

python3 make_grid.py <logo.jpg> <base skin dir> <params.json> <skin images dir> <out skin dir>

<base skin dir> is the SDK generator's output for ui.json (TUI.json + Q-Links.json). This script
  * draws the grid pictures (backgrounds, a step cell per lane colour, lane name buttons),
  * appends four GRID tabs (lanes 1-7 / 8-14, steps 1-16 / 17-32) bound to the plugin's cell parameters,
  * groups the tabs on function keys: MAIN+LANES, GRID x4, lanes 1-7, lanes 8-14,
  * copies the skin images from <skin images dir> (make_skin2.py output) and writes everything to <out skin dir>.
"""
import copy, json, os, shutil, sys
LOGO, BASE, PARAMS, IMGS, OUT = sys.argv[1:6]
sys.argv = [sys.argv[0], LOGO, IMGS]
import make_skin2 as S          # helpers and palette (its build() only runs as a script)
from make_skin2 import surface, to_pil, rrect, split, text, base_bg, screen_paste, CUBE, CYAN, PINK, WHITE, MONO, W, H
import cairocffi as cairo

os.makedirs(OUT, exist_ok=True)
LANES = S.LANES
TAGS = ["LpA", "LpB", "Grn", "Rng", "Vnl", "Spc", "Ton", "Crs", "Flt", "Phs", "Mod", "Dly", "Rev", "Lvl"]
ROWS, COLS = 7, 16
LX, LW = 12, 152                 # lane name button
CX0, CP, CWID = 176, 56, 48      # cells: first x, pitch, width   (48 px wide, 8 px apart)
RY0, RP, RH = 52, 64, 56         # rows: first y, pitch, height
KY = 511                         # bottom knob row (Pattern, Loop Len, Resolution, Swing)
KX = S.X


def lane_col(l):
    t = l / 13.0
    return tuple(CYAN[k] * (1 - t) + PINK[k] * t for k in range(3))


def save(img, name):
    img.save(os.path.join(OUT, name))


def cell_img(on, col=None, beat=False):
    s, c = surface(CWID, RH)
    rrect(c, 2, 2, CWID - 4, RH - 4, 6)
    if on:
        g = cairo.LinearGradient(0, 0, 0, RH)
        g.add_color_stop_rgba(0, *col, 0.95); g.add_color_stop_rgba(1, *[v * 0.6 for v in col], 0.95)
        c.set_source(g); c.fill_preserve()
        c.set_source_rgba(*WHITE, 0.95); c.set_line_width(2); c.stroke()
        c.set_source_rgba(1, 1, 1, 0.35); c.rectangle(8, 8, CWID - 16, 3); c.fill()
        s.flush(); return split(to_pil(s), dx=1, keep=1.0)
    c.set_source_rgba(1, 1, 1, 0.07 if beat else 0.035); c.fill_preserve()
    c.set_source_rgba(*WHITE, 0.42 if beat else 0.24); c.set_line_width(1.5); c.stroke()
    s.flush(); return to_pil(s)


def lane_img(l, on):
    s, c = surface(LW, RH)
    col = lane_col(l)
    rrect(c, 2, 2, LW - 4, RH - 4, 8)
    c.set_source_rgba(0, 0, 0, 0.75); c.fill_preserve()
    c.set_source_rgba(*(col if on else WHITE), 0.95 if on else 0.3); c.set_line_width(2); c.stroke()
    c.set_source_rgba(*col, 1.0 if on else 0.25); c.rectangle(10, 12, 6, RH - 24); c.fill()
    text(c, f"{l + 1:02d}", 24, 22, 14, col if on else WHITE, MONO, alpha=1.0 if on else 0.45)
    if not on: text(c, "OFF", LW - 12, 22, 14, WHITE, MONO, alpha=0.6, anchor="r")
    nm = LANES[l].upper()
    text(c, nm, 24, 45, 19 if len(nm) <= 9 else 17, WHITE, MONO, alpha=0.95 if on else 0.45)
    s.flush(); return split(to_pil(s), dx=1, keep=1.0) if on else to_pil(s)


def clean_bg():
    s, c = surface(W, H)
    c.set_source_rgb(*S.BG); c.paint()
    c.set_line_width(1)
    for x in range(0, W, 32):
        c.set_source_rgba(1, 1, 1, 0.03); c.move_to(x + .5, 40); c.line_to(x + .5, H); c.stroke()
    for y in range(40, H, 32):
        c.set_source_rgba(1, 1, 1, 0.03); c.move_to(0, y + .5); c.line_to(W, y + .5); c.stroke()
    for y in range(0, H, 3):
        c.set_source_rgba(0, 0, 0, 0.22); c.rectangle(0, y, W, 1); c.fill()
    c.set_source_rgba(0, 0, 0, 0.9); c.rectangle(0, 0, W, 40); c.fill()
    c.set_source_rgba(*WHITE, 0.9); c.set_line_width(1.5); c.move_to(0, 40.5); c.line_to(W, 40.5); c.stroke()
    c.set_source_rgba(*CYAN, 0.6); c.move_to(0, 42.5); c.line_to(W * 0.62, 42.5); c.stroke()
    c.set_source_rgba(*PINK, 0.6); c.move_to(W * 0.38, 38.5); c.line_to(W, 38.5); c.stroke()
    return s, c


def grid_bg(lanes0, step0, title, sub):
    s, c = clean_bg()
    # step numbers over the columns, beat groups as faint panels
    for k in range(COLS):
        x = CX0 + k * CP
        st = step0 + k + 1
        beat = k % 4 == 0
        text(c, str(st), x + CWID / 2, 29, 19 if beat else 16, CYAN if beat else WHITE, MONO, bold=beat,
             alpha=1.0 if beat else 0.65, anchor="c")
        if beat:
            c.set_source_rgba(1, 1, 1, 0.03); rrect(c, x - 4, RY0 - 4, 4 * CP, ROWS * RP, 6); c.fill()
            c.set_source_rgba(*WHITE, 0.18); c.set_line_width(1); rrect(c, x - 3.5, RY0 - 3.5, 4 * CP - 1, ROWS * RP - 1, 6); c.stroke()
    text(c, title, LX + 44, 29, 20, WHITE, MONO)
    a, b = sub.split("  ·  ")
    text(c, a, W - 18, 19, 13, PINK, MONO, alpha=0.95, anchor="r")
    text(c, b, W - 18, 35, 13, CYAN, MONO, alpha=0.95, anchor="r")
    # bottom panel for the knobs
    for i in range(4):
        x = KX[i]
        c.set_source_rgba(0, 0, 0, 0.72); rrect(c, x, KY, S.CW, S.CH, 6); c.fill()
        c.set_line_width(1.4); c.set_source_rgba(*WHITE, 0.55); rrect(c, x + .5, KY + .5, S.CW - 1, S.CH - 1, 6); c.stroke()
    s.flush()
    img = to_pil(s).convert("RGB")
    screen_paste(img, CUBE, (12, 1), (42, 40), 1.0, feather=0.05)
    return img


# ---------- pictures ----------
for l in range(14):
    save(cell_img(True, lane_col(l)), f"cell_on_{l + 1}.png")
    save(lane_img(l, True), f"lane_on_{l + 1}.png"); save(lane_img(l, False), f"lane_off_{l + 1}.png")
save(cell_img(False), "cell_off.png"); save(cell_img(False, beat=True), "cell_off_beat.png")
PAGES = [  # (tab name, first lane, first step, title, sub)
    ("1-7 A", 0, 0, "GRID", "LANES 1-7  ·  STEPS 1-16"),
    ("1-7 B", 0, 16, "GRID", "LANES 1-7  ·  STEPS 17-32"),
    ("8-14 A", 7, 0, "GRID", "LANES 8-14  ·  STEPS 1-16"),
    ("8-14 B", 7, 16, "GRID", "LANES 8-14  ·  STEPS 17-32"),
]
for i, (tn, l0, s0, ti, sub) in enumerate(PAGES):
    grid_bg(l0, s0, ti, sub).save(os.path.join(OUT, f"bg_grid{i + 1}.png"))

# ---------- skin files ----------
params = json.load(open(PARAMS))["params"]
idx = {p["name"]: p["index"] for p in params}
tui = json.load(open(os.path.join(BASE, "TUI.json")))
ql = json.load(open(os.path.join(BASE, "Q-Links.json")))
tabs = tui["pageData"]["tabs"]
qmap = ql["Screen Mode Q-Links"]["map"]
assert len(tabs) == 16 and len(qmap) == 16

main_nodes = {c["componentData"]["name"]: c for c in tabs[0]["componentDefinition"]["componentsData"]}


def node(name, typ, data, param, bounds, focus="No"):
    return {"version": 2, "componentData": {"version": 1, "name": name, "type": typ, "data": data},
            "handle remapping": {"version": 1, "map": [{"key": "Data", "value": f"Parameter {param}"}]},
            "bounds": {"version": 1, "acceptsHWFocus": focus, "showWhenDataModelInvalid": "Hide",
                       "whenVisible": "Always", "boundsType": "Absolute", "bounds": bounds}}


def button(on, off, h="Data"):
    return {"version": 2, "onImage": on, "offImage": off, "buttonId": 1, "numButtonsInGroup": 1,
            "handleName": h, "gestureBehaviour": "Instant"}


KNOBS = ["Pattern", "Loop Len", "Resolution", "Swing"]
grid_tabs, grid_q = [], []
for i, (tn, l0, s0, ti, sub) in enumerate(PAGES):
    comps = []
    for r in range(ROWS):
        l = l0 + r
        y = RY0 + r * RP
        comps.append(node(f"{TAGS[l]} On", "Button", button(f"lane_on_{l + 1}.png", f"lane_off_{l + 1}.png"),
                          idx[f"{TAGS[l]} On"], f"{LX} {y} {LW} {RH}"))
        for k in range(COLS):
            st = s0 + k
            comps.append(node(f"{TAGS[l]} Step {st + 1}", "Button",
                              button(f"cell_on_{l + 1}.png", "cell_off_beat.png" if k % 4 == 0 else "cell_off.png"),
                              idx[f"{TAGS[l]} Step {st + 1}"], f"{CX0 + k * CP} {y} {CWID} {RH}"))
    q = {f"Q-Link {n}": -1 for n in range(1, 17)}
    for j, kn in enumerate(KNOBS):
        nd = copy.deepcopy(main_nodes[kn])
        nd["bounds"]["bounds"] = f"{KX[j]} {KY} {S.CW} {S.CH}"
        comps.append(nd)
        q[f"Q-Link {13 + j}"] = idx[kn]
    cd = copy.deepcopy(tabs[0]["componentDefinition"])
    cd["backgroundData"]["focussed"]["image"] = cd["backgroundData"]["unfocussed"]["image"] = f"bg_grid{i + 1}.png"
    cd["componentsData"] = comps
    grid_tabs.append({"version": 1, "tabName": tn, "fnKeyIndex": 1, "fnKeySubIndex": i, "componentDefinition": cd,
                      "qlinkBoundsData": [f"13 {KY - 10} 1258 {S.CH + 20}"]})
    grid_q.append({"Tab": 2, "SubTab": i + 1, "Bank Direction": qmap[0]["Bank Direction"], "Q-Links": q})

# function keys: MAIN/LANES, GRID x4, lanes 1-7, lanes 8-14
layout = [(0, 0), (0, 1)] + [(2, k) for k in range(7)] + [(3, k) for k in range(7)]
for t, m, (fk, sk) in zip(tabs, qmap, layout):
    t["fnKeyIndex"], t["fnKeySubIndex"] = fk, sk
    m["Tab"], m["SubTab"] = fk + 1, sk + 1
tui["pageData"]["tabs"] = tabs[:2] + grid_tabs + tabs[2:]
ql["Screen Mode Q-Links"]["map"] = qmap[:2] + grid_q + qmap[2:]
json.dump(tui, open(os.path.join(OUT, "TUI.json"), "w"), indent=1)
json.dump(ql, open(os.path.join(OUT, "Q-Links.json"), "w"), indent=1)

# kit pictures the generator wrote, then this skin's own pictures over them
for f in os.listdir(BASE):
    if f.endswith(".png"): shutil.copy(os.path.join(BASE, f), os.path.join(OUT, f))
for f in os.listdir(IMGS):
    if f.endswith(".png"): shutil.copy(os.path.join(IMGS, f), os.path.join(OUT, f))
print("grid pages written:", len(grid_tabs), "tabs total:", len(tui["pageData"]["tabs"]))
