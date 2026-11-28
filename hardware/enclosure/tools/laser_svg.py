"""Make the 1:1 laser artwork for the fridge dock front plate.

Coordinates match the SolidCraft model (mm, X right, Y up, origin at plate
centre); SVG flips Y. Two layers by colour:
  black  #000000  engrave (labels, spec text, ticks)
  red    #FF0000  guide only (plate outline, pockets, screws, dots) - set to "ignore"
"""
import sys
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen

font_path, out_path = sys.argv[1], sys.argv[2]
font = TTFont(font_path)
gs = font.getGlyphSet()
cmap = font.getBestCmap()
cap = font["OS/2"].sCapHeight
hmtx = font["hmtx"]

W, H = 108.8, 124.0
R = 4.0
pw, ph, gap_x, gap_y, m_bot, scr_in = 38.4, 46.0, 18.0, 10.0, 11.0, 6.0
pitch_x, pitch_y = pw + gap_x, ph + gap_y
bx = [-pitch_x / 2, pitch_x / 2]
by1 = -H / 2 + m_bot + ph / 2
by = [by1, by1 + pitch_y]


def text_path(s, x, y_mid, h, align="left", spacing=0.0):
    """Glyph outlines as one SVG path string; y_mid is the cap-height middle (model Y)."""
    k = h / cap
    widths = [hmtx[cmap[ord(c)]][0] * k for c in s]
    total = sum(widths) + spacing * (len(s) - 1)
    x0 = x - (total / 2 if align == "center" else total if align == "right" else 0)
    base = y_mid - h / 2
    parts = []
    for c, w in zip(s, widths):
        pen = SVGPathPen(gs)
        # model coords -> SVG: x' = x0 + k*gx, y' = -(base + k*gy)
        gs[cmap[ord(c)]].draw(TransformPen(pen, (k, 0, 0, -k, x0, -base)))
        parts.append(pen.getCommands())
        x0 += w + spacing
    return " ".join(parts)


def text_width(s, h, spacing=0.0):
    k = h / cap
    return sum(hmtx[cmap[ord(c)]][0] * k for c in s) + spacing * (len(s) - 1)


def rrect(cx, cy, w, h, r):
    x, y = cx - w / 2, -(cy + h / 2)
    return f'<rect x="{x:.3f}" y="{y:.3f}" width="{w:.3f}" height="{h:.3f}" rx="{r}" ry="{r}"/>'


eng = []  # engrave paths
lab_h = 3.6
top_y, bot_y = H / 2 - scr_in, -(H / 2 - scr_in)  # label and dot rows sit on the screw rows
for name, x, y in [("01", bx[0], top_y), ("02", bx[1], top_y), ("03", bx[0], bot_y), ("04", bx[1], bot_y)]:
    eng.append(text_path(name, x - 2.0, y, lab_h, spacing=0.3))

# spec text
eng.append(text_path("TD-4  TIMER DOCK", 0.0, bot_y, 2.0, align="center", spacing=0.35))
# "USB-C 5V" + DC symbol, centred as a group over the USB-C exit (x = 1)
usb_txt = "USB-C  5V"
tw = text_width(usb_txt, 2.0, 0.35)
group_w = tw + 0.8 + 3.2
gx = 1.0 - group_w / 2
eng.append(text_path(usb_txt, gx, top_y, 2.0, spacing=0.35))
sx = gx + tw + 0.8
dc = []
dc.append(f'M{sx:.3f},{-(top_y + 0.45):.3f} h3.2 v0.3 h-3.2 Z')
for i in range(3):
    dc.append(f'M{sx + i * 1.15:.3f},{-(top_y - 0.45):.3f} h0.8 v0.3 h-0.8 Z')
eng.append(" ".join(dc))

# hairline ticks at each puck's centre height, both outer margins
ticks = []
for y in by:
    yc = y - 0.4
    for x0 in (-52.6, 49.6):
        ticks.append(f'M{x0:.3f},{-(yc + 0.15):.3f} h3.0 v0.3 h-3.0 Z')
eng.append(" ".join(ticks))

guide = [rrect(0, 0, W, H, R)]
for x in bx:
    for y in by:
        guide.append(rrect(x, y, pw, ph, 6.9))
for sx_, sy_ in [(1, 1), (-1, 1), (1, -1), (-1, -1)]:
    guide.append(f'<circle cx="{sx_ * (W / 2 - scr_in):.3f}" cy="{-sy_ * (H / 2 - scr_in):.3f}" r="3.3"/>')
for x, y in [(bx[0] - 5, top_y), (bx[1] - 5, top_y), (bx[0] - 5, bot_y), (bx[1] - 5, bot_y)]:
    guide.append(f'<circle cx="{x:.3f}" cy="{-y:.3f}" r="1.7"/>')

svg = f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="{W}mm" height="{H}mm" viewBox="{-W/2} {-H/2} {W} {H}">
  <title>Fridge dock front plate - laser artwork 1:1 (black = engrave, red = guide only)</title>
  <g id="guide" fill="none" stroke="#FF0000" stroke-width="0.1">
    {chr(10).join("    " + g for g in guide).strip()}
  </g>
  <g id="engrave" fill="#000000" stroke="none">
    <path d="{" ".join(eng)}"/>
  </g>
</svg>
'''
open(out_path, "w").write(svg)
print("wrote", out_path)
