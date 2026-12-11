import base64, random, subprocess, sys, os
from PIL import Image, ImageEnhance
skins, out = sys.argv[1], sys.argv[2]
MAG, CYA, LIME, VIO, BG = '#ff2bd6', '#36e3ff', '#b6ff3c', '#9a6bff', '#0d0618'
PAL = [MAG, CYA, LIME, VIO]
FONT = "font-family='Noto Sans CJK JP' font-weight='900'"

def b64png(path, w, h, dim):
    im = Image.open(path).convert('RGB').resize((w, h), Image.LANCZOS)
    im = ImageEnhance.Brightness(im).enhance(dim)
    p = '/tmp/_bg.png'; im.save(p)
    return 'data:image/png;base64,' + base64.b64encode(open(p, 'rb').read()).decode()

def grid(x0, y0, cw, ch, gap, lanes, steps, seed, r):
    rnd = random.Random(seed); s = []
    for L in range(lanes):
        col = PAL[L % 4]; st = 0
        while st < steps:
            if rnd.random() < 0.55:
                n = min(rnd.choice([1, 2, 2, 3, 4, 6]), steps - st)
                s.append("<rect x='%.1f' y='%.1f' width='%.1f' height='%.1f' rx='%.1f' fill='%s'/>" %
                         (x0 + st * (cw + gap), y0 + L * (ch + gap), n * cw + (n - 1) * gap, ch, r, col))
                st += n + 1
            else:
                s.append("<rect x='%.1f' y='%.1f' width='%.1f' height='%.1f' rx='%.1f' fill='#ffffff' fill-opacity='0.06'/>" %
                         (x0 + st * (cw + gap), y0 + L * (ch + gap), cw, ch, r))
                st += 1
    return ''.join(s)

def glitch_text(x, y, size, text, spacing, anchor='start', off=None):
    off = off if off is not None else size * 0.045
    t = "<text x='%g' y='%g' font-size='%g' letter-spacing='%g' text-anchor='%s' %s fill='%s'%s>%s</text>"
    return (t % (x - off, y, size, spacing, anchor, FONT, CYA, " fill-opacity='0.85'", text) +
            t % (x + off, y, size, spacing, anchor, FONT, MAG, " fill-opacity='0.85'", text) +
            t % (x, y, size, spacing, anchor, FONT, '#ffffff', '', text))

# ---------- catalog screenshot 1280x628 ----------
W, H = 1280, 628
bg = b64png(os.path.join(skins, 'bg_lanes.png'), W, H, 0.55)
gx, gy, cw, ch, gap = 626, 140, 33, 20, 4      # 16 steps x 14 lanes panel on the right
gw, gh = 16 * cw + 15 * gap, 14 * ch + 13 * gap
playhead = gx + 5 * (cw + gap) - 2
svg = f"""<svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' width='{W}' height='{H}'>
<defs>
 <filter id='glow' x='-20%' y='-20%' width='140%' height='140%'><feGaussianBlur stdDeviation='6'/></filter>
 <linearGradient id='fade' x1='0' x2='1'><stop offset='0' stop-color='{BG}' stop-opacity='0.92'/><stop offset='0.55' stop-color='{BG}' stop-opacity='0.55'/><stop offset='1' stop-color='{BG}' stop-opacity='0.25'/></linearGradient>
</defs>
<image href='{bg}' x='0' y='0' width='{W}' height='{H}'/>
<rect width='{W}' height='{H}' fill='url(#fade)'/>
<rect width='{W}' height='46' fill='{BG}'/>
<rect x='{gx-18}' y='{gy-18}' width='{gw+36}' height='{gh+36}' rx='14' fill='#0b0514' fill-opacity='0.82' stroke='{MAG}' stroke-opacity='0.55' stroke-width='2'/>
<g filter='url(#glow)' opacity='0.55'>{grid(gx, gy, cw, ch, gap, 14, 16, 7, 4)}</g>
{grid(gx, gy, cw, ch, gap, 14, 16, 7, 4)}
<rect x='{playhead}' y='{gy-10}' width='4' height='{gh+20}' fill='#ffffff' fill-opacity='0.9'/>
<rect x='{playhead-6}' y='{gy-10}' width='16' height='{gh+20}' fill='#ffffff' fill-opacity='0.12'/>
<text x='60' y='112' font-size='26' letter-spacing='6' {FONT} fill='{LIME}'>ECHOSCAPE</text>
{glitch_text(56, 236, 112, 'GLITCH', 2)}
{glitch_text(56, 352, 112, 'GRID', 2)}
<text x='60' y='424' font-size='46' {FONT} fill='{CYA}'>グリッチ</text>
<text x='60' y='488' font-size='27' font-family='DejaVu Sans' font-weight='bold' fill='#ffffff'>14-lane step-sequenced multi-FX</text>
<text x='60' y='526' font-size='22' font-family='DejaVu Sans' fill='#c9b6ff'>Looper · Grain · Vinyl · Crush · Delay · Reverb + 8 more</text>
<rect x='60' y='554' width='212' height='38' rx='19' fill='{MAG}'/>
<text x='166' y='580' font-size='20' text-anchor='middle' font-family='DejaVu Sans' font-weight='bold' fill='#ffffff'>MPC EFFECT</text>
<rect x='286' y='554' width='196' height='38' rx='19' fill='none' stroke='{CYA}' stroke-width='2'/>
<text x='384' y='580' font-size='20' text-anchor='middle' font-family='DejaVu Sans' font-weight='bold' fill='{CYA}'>12 PATTERNS</text>
</svg>"""
open(os.path.join(out, 'catalog.svg'), 'w').write(svg)

# ---------- MPC Instruments-browser tile 270x110 ----------
W, H = 270, 110
bg2 = b64png(os.path.join(skins, 'bg_lanes.png'), 540, 220, 0.45)
tx, ty, tcw, tch, tg = 152, 10.5, 5.2, 5, 1.5
tgw = 16 * tcw + 15 * tg
tile = f"""<svg xmlns='http://www.w3.org/2000/svg' width='{W}' height='{H}'>
<image href='{bg2}' x='-135' y='-30' width='540' height='220'/>
<rect width='{W}' height='{H}' fill='{BG}' fill-opacity='0.55'/>
<rect x='{tx-6}' y='{ty-6}' width='{tgw+12}' height='{14*tch+13*tg+12}' rx='5' fill='#0b0514' fill-opacity='0.85' stroke='{MAG}' stroke-opacity='0.6'/>
{grid(tx, ty, tcw, tch, tg, 14, 16, 7, 1)}
<rect x='{tx+5*(tcw+tg)-1}' y='{ty-4}' width='1.6' height='{14*tch+13*tg+8}' fill='#ffffff'/>
<text x='12' y='26' font-size='10.5' letter-spacing='2.2' {FONT} fill='{LIME}'>ECHOSCAPE</text>
{glitch_text(10, 62, 33, 'GLITCH', 0.3, off=1.4)}
{glitch_text(10, 95, 33, 'GRID', 0.3, off=1.4)}
<rect x='0.5' y='0.5' width='{W-1}' height='{H-1}' fill='none' stroke='{MAG}' stroke-opacity='0.7'/>
</svg>"""
open(os.path.join(out, 'tile.svg'), 'w').write(tile)
for n, w, h in [('catalog', 1280, 628), ('tile', 270, 110)]:
    subprocess.check_call(['rsvg-convert', '-w', str(w), '-h', str(h), os.path.join(out, n + '.svg'), '-o', os.path.join(out, n + '.png')])
print('ok')
