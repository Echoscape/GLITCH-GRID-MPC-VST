import sys, os
from PIL import Image, ImageDraw, ImageFont
skins, outd = sys.argv[1], sys.argv[2]
F = lambda s, b=True: ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans%s.ttf' % ('-Bold' if b else ''), s)
knob = Image.open(os.path.join(skins, 'knob_uni.png')).convert('RGBA'); kb = Image.open(os.path.join(skins, 'knob_bi.png')).convert('RGBA')
ton = Image.open(os.path.join(skins, 'toggle_on.png')).convert('RGBA'); toff = Image.open(os.path.join(skins, 'toggle_off.png')).convert('RGBA')
frame = lambda s, i, n=127: s.crop((0, s.height // n * i, s.width, s.height // n * (i + 1)))
X = [23, 343, 663, 983]; Y = [45, 196, 346, 497]
def render(bg, controls):
    img = Image.open(os.path.join(skins, bg)).convert('RGBA')
    ov = Image.new('RGBA', img.size, (0, 0, 0, 0)); od = ImageDraw.Draw(ov)
    for i in range(len(controls)):
        x, y = X[i % 4], Y[i // 4]
        od.rounded_rectangle([x, y, x + 278, y + 107], 8, fill=(18, 14, 28, 225), outline=(255, 43, 214, 90))
    img.alpha_composite(ov); d = ImageDraw.Draw(img)
    for i, (name, val, kind, pos) in enumerate(controls):
        x, y = X[i % 4], Y[i // 4]
        if kind == 'switch':
            d.text((x + 14, y + 14), name, font=F(20), fill=(255, 255, 255))
            img.alpha_composite(ton if pos else toff, (x + 14, y + 52)); d.text((x + 90, y + 58), val, font=F(18, False), fill=(183, 156, 255))
        else:
            img.alpha_composite(frame(kb if kind == 'bi' else knob, int(pos * 126)), (x + 8, y + 8))
            d.text((x + 108, y + 28), name, font=F(20), fill=(255, 255, 255)); d.text((x + 108, y + 58), val, font=F(19, False), fill=(183, 156, 255))
    return img.convert('RGB')
main = [('Mix','100%','knob',1),('Mix Mode','Linear','knob',0),('Pattern','3','knob',2/11),('Grid Set','Holy','knob',.03),
        ('Resolution','1/16','knob',0),('Loop Len','32','knob',1),('Swing','18%','knob',.18),('Chaos','10%','knob',.1),
        ('Clock','Host','switch',0),('Gain','+0.0 dB','bi',.5),('Master','0.0 dB','knob',.9)]
names = ['LpA','LpB','Grn','Rng','Vnl','Spc','Ton','Crs','Flt','Phs','Mod','Dly','Rev','Lvl']
ons = [1,1,0,0,1,0,1,1,1,0,1,1,1,0]
lanes = [(n + ' On', 'On' if o else 'Off', 'switch', o) for n, o in zip(names, ons)]
lpa = [('LpA On','On','switch',1),('LpA Mix','100%','knob',1),('LpA Mode','Sync','knob',0),('LpA Chance','85%','knob',.85),
       ('LpA P1','Sz 1/8','knob',.5),('LpA P2','Sw 0%','knob',0),('LpA P3','Tr Off','knob',0),('LpA P4','Am 100%','knob',1),
       ('LpA Src','Euclid','knob',.5),('LpA Hits','5','knob',5/32),('LpA Block','2','knob',1/7),('LpA Rotate','3','knob',3/31),('LpA Retrig','Step','switch',1)]
dly = [('Dly On','On','switch',1),('Dly Mix','62%','knob',.62),('Dly Mode','Ping-Pong','knob',.5),('Dly Chance','100%','knob',1),
       ('Dly P1','Tm 3/16','knob',.45),('Dly P2','Pt 4','knob',.3),('Dly P3','Pi +12','knob',.75),('Dly P4','Dc 55%','knob',.55),
       ('Dly Src','Grid','knob',0),('Dly Hits','4','knob',4/32),('Dly Block','1','knob',0),('Dly Rotate','0','knob',0),('Dly Retrig','Block','switch',0)]
for fn, bg, c in [('page-main.png','bg_main.png',main),('page-lanes.png','bg_lanes.png',lanes),
                  ('page-lane01-looper-a.png','bg_lane1.png',lpa),('page-lane12-delay.png','bg_lane12.png',dly)]:
    render(bg, c).save(os.path.join(outd, fn)); print(fn)
