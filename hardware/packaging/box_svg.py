"""Make the laser cut files for the gift box: 3 mm basswood ply, finger joints.

Clamshell box with a neck. A base tray and a lid tray share one outer size,
so the closed box reads as one slab with a seam line. A liner ring glued
inside the base stands proud of the base rim and locates the lid.

  base tray   floor + 4 walls, finger jointed, open top
  liner       4 plain strips, butt glued into a ring on the base floor;
              holds the base foam and stands `neck` above the base rim
  lid tray    top + 4 walls, finger jointed, open bottom

Inside, from the base floor up (mm), four 5 mm EVA layers (see foam_svg.py):
  0-10   base foam inside the liner, foam_w x foam_d: floor + dock cutout
  5-20   dock, 13.5 mm pucks on top to 33.5
  27     liner top (neck), 1.5 mm under the lid foam
  28.5-38.5  lid foam, fills the lid: puck holes + top
  38.5   lid top, inside: foam + dock + pucks + foam with no squeeze.

The box is not for shipping, so nothing is compressed. Size it for the
thickest foam layer (--foam); thinner foam leaves a little play. The base
stays 23 inside and the lid is 2f + 5.5.

Layers by colour (xTool XCS: one layer each):
  red   #FF0000  cut
  blue  #0000FF  score (liner placement guide on the floor's inside face)
  black #000000  engrave fill (lid top: TD-4 TIMER DOCK and a 1:4 line drawing of the dock and pucks)

Every part is kerf compensated: outlines grow by kerf/2, so tabs and slots
come out at their drawn size. Cut `kerf-test` first and set --kerf from it.

Usage:
  uv run --with fonttools python box_svg.py [--t 2.75] [--foam 5.0] [--kerf 0.15]
         [--sheet 304.8 457.2] [--out DIR]
"""
import argparse
from pathlib import Path

HERE = Path(__file__).resolve().parent
FONT = HERE.parent.parent / "assets/fonts/BarlowCondensed-SemiBold.ttf"

# Plan shapes for the lid drawing (mm, origin at the dock centre).
# Dock and bay layout from fridge-dock.sc; puck case from puck-back-cover.sc.
DOCK_W, DOCK_H, DOCK_R = 108.8, 124.0, 4.0
PUCK_W, PUCK_H, PUCK_R = 37.6, 45.2, 6.5
BAY_X, BAY_Y = 28.2, 28.0                       # bay centres at (+-BAY_X, +-BAY_Y)
ICON_SCALE, ICON_LINE = 0.25, 0.4               # drawing scale, engraved line width


class Dims:
    """Every size of the box, from the foam and the measured ply thickness."""

    def __init__(self, t=2.75, foam_t=5.0, squeeze=0.0, foam=(140.0, 155.0), base_h=23.0,
                 neck=4.0, neck_gap=0.25, finger=10.0):
        # inside height = floor foam + dock 15 + pucks 13.5 + lid top foam - squeeze
        lid_h = 2 * foam_t + 28.5 - squeeze - base_h
        self.t, self.foam_t = t, foam_t
        self.foam_w, self.foam_d = foam
        self.base_h, self.lid_h = base_h, lid_h        # inside heights, base floor to rim / rim to lid top
        self.neck, self.neck_gap, self.finger = neck, neck_gap, finger
        self.liner_w = self.foam_w + 2 * t             # liner outside
        self.liner_d = self.foam_d + 2 * t
        self.liner_h = base_h + neck
        self.in_w = self.liner_w + 2 * neck_gap        # tray inside, base and lid
        self.in_d = self.liner_d + 2 * neck_gap
        self.W = self.in_w + 2 * t                     # tray outside
        self.D = self.in_d + 2 * t
        self.Hb = base_h + t                           # base tray outside height
        self.Hl = lid_h + t                            # lid tray outside height


# ---------------------------------------------------------------- finger joints

def odd_count(length, target):
    n = max(3, round(length / target))
    return n if n % 2 else n + 1


def segments(a, b, n):
    w = (b - a) / n
    return [(a + i * w, a + (i + 1) * w) for i in range(n)]


def edge_bottom(L, t, n, corner_owned):
    """Intervals (a, b, inset) along a wall or panel edge that mates the floor/top.

    The middle [t, L-t] is split into n segments; the floor owns the even ones.
    corner_owned: whether this part owns the corner cube [0, t] at each end.
    """
    c = 0.0 if corner_owned else t
    mid = segments(t, L - t, n)
    return [(0.0, t, c)] + [(a, b, 0.0 if i % 2 else t) for i, (a, b) in enumerate(mid)] + [(L - t, L, c)]


def edge_floor(L, t, n):
    mid = segments(t, L - t, n)
    return [(0.0, t, t)] + [(a, b, 0.0 if i % 2 == 0 else t) for i, (a, b) in enumerate(mid)] + [(L - t, L, t)]


def edge_corner(H, n, t, owns_even):
    """Vertical corner joint between front/back (owns even) and the sides (own odd)."""
    return [(a, b, 0.0 if (i % 2 == 0) == owns_even else t) for i, (a, b) in enumerate(segments(0.0, H, n))]


def flat(L):
    return [(0.0, L, 0.0)]


def outline(L, H, bottom, right, top, left):
    """Rectilinear CCW polygon of an L x H panel from per-edge inset intervals.

    bottom/top run along u (0..L), left/right along v (0..H); every interval is
    (start, end, inset) measured from that edge, in the edge's own 0..len coords.
    """
    B = [q for a, b, d in bottom for q in ((a, d), (b, d))]
    B[0], B[-1] = (left[0][2], B[0][1]), (L - right[0][2], B[-1][1])
    R = [q for a, b, d in right for q in ((L - d, a), (L - d, b))]
    R[0], R[-1] = (R[0][0], bottom[-1][2]), (R[-1][0], H - top[-1][2])
    T = [q for a, b, d in reversed(top) for q in ((b, H - d), (a, H - d))]
    T[0], T[-1] = (L - right[-1][2], T[0][1]), (left[-1][2], T[-1][1])
    Lf = [q for a, b, d in reversed(left) for q in ((d, b), (d, a))]
    Lf[0], Lf[-1] = (Lf[0][0], H - top[0][2]), (Lf[-1][0], bottom[0][2])
    return clean(B + R + T + Lf)


def clean(pts):
    out = []
    for p in pts:
        p = (round(p[0], 6), round(p[1], 6))
        if not out or p != out[-1]:
            out.append(p)
    if out[0] == out[-1]:
        out.pop()
    changed = True
    while changed:  # drop collinear points
        changed = False
        for i in range(len(out)):
            a, b, c = out[i - 1], out[i], out[(i + 1) % len(out)]
            if (a[0] == b[0] == c[0]) or (a[1] == b[1] == c[1]):
                out.pop(i)
                changed = True
                break
    return out


def offset(pts, k):
    """Grow a CCW rectilinear polygon by k (mitred)."""
    if k == 0:
        return pts
    n = len(pts)

    def normal(p, q):
        dx, dy = q[0] - p[0], q[1] - p[1]
        m = abs(dx) + abs(dy)
        return (dy / m, -dx / m)

    out = []
    for i in range(n):
        p0, p1, p2 = pts[i - 1], pts[i], pts[(i + 1) % n]
        a, b = normal(p0, p1), normal(p1, p2)
        out.append((p1[0] + k * (a[0] + b[0]), p1[1] + k * (a[1] + b[1])))
    return out


def area(pts):
    return sum(p[0] * q[1] - q[0] * p[1] for p, q in zip(pts, pts[1:] + pts[:1])) / 2


# ---------------------------------------------------------------- parts

class Part:
    def __init__(self, name, L, H, poly, place=None, score=(), engrave=()):
        self.name, self.L, self.H, self.poly = name, L, H, poly
        self.place = place      # (origin xyz, u axis, v axis, thickness axis) for the 3D check
        self.score = list(score)      # polylines in local coords
        self.engrave = list(engrave)  # SVG path strings in local coords (v up)


def tray(d, prefix, Hz, z0, flip):
    """Floor/top panel and 4 walls of one tray. flip=True builds it upside down at z0 (the lid)."""
    t = d.t
    nx, ny = odd_count(d.W - 2 * t, d.finger), odd_count(d.D - 2 * t, d.finger)
    nz = odd_count(Hz, d.finger)
    W, D = d.W, d.D

    zt = (z0 + Hz - t) if flip else z0          # panel bottom face
    vz = -1 if flip else 1
    wz0 = z0 + Hz if flip else z0
    parts = []
    fl = outline(W, D, edge_floor(W, t, nx), edge_floor(D, t, ny), edge_floor(W, t, nx), edge_floor(D, t, ny))
    parts.append(Part(f"{prefix}-{'top' if flip else 'floor'}", W, D, fl,
                      place=((0, 0, zt), (1, 0, 0), (0, 1, 0), (0, 0, 1))))
    fb = outline(W, Hz, edge_bottom(W, t, nx, True), edge_corner(Hz, nz, t, True), flat(W), edge_corner(Hz, nz, t, True))
    sd = outline(D, Hz, edge_bottom(D, t, ny, False), edge_corner(Hz, nz, t, False), flat(D), edge_corner(Hz, nz, t, False))
    parts.append(Part(f"{prefix}-front", W, Hz, fb, place=((0, 0, wz0), (1, 0, 0), (0, 0, vz), (0, 1, 0))))
    parts.append(Part(f"{prefix}-back", W, Hz, fb, place=((0, D - t, wz0), (1, 0, 0), (0, 0, vz), (0, 1, 0))))
    parts.append(Part(f"{prefix}-left", D, Hz, sd, place=((0, 0, wz0), (0, 1, 0), (0, 0, vz), (1, 0, 0))))
    parts.append(Part(f"{prefix}-right", D, Hz, sd, place=((W - t, 0, wz0), (0, 1, 0), (0, 0, vz), (1, 0, 0))))
    return parts


def rect(L, H):
    return [(0.0, 0.0), (L, 0.0), (L, H), (0.0, H)]


def liner(d):
    t, g = d.t, d.neck_gap
    x0, y0 = t + g, t + g
    return [
        Part("liner-long-left", d.liner_d, d.liner_h, rect(d.liner_d, d.liner_h),
             place=((x0, y0, t), (0, 1, 0), (0, 0, 1), (1, 0, 0))),
        Part("liner-long-right", d.liner_d, d.liner_h, rect(d.liner_d, d.liner_h),
             place=((x0 + d.liner_w - t, y0, t), (0, 1, 0), (0, 0, 1), (1, 0, 0))),
        Part("liner-short-front", d.foam_w, d.liner_h, rect(d.foam_w, d.liner_h),
             place=((x0 + t, y0, t), (1, 0, 0), (0, 0, 1), (0, 1, 0))),
        Part("liner-short-back", d.foam_w, d.liner_h, rect(d.foam_w, d.liner_h),
             place=((x0 + t, y0 + d.liner_d - t, t), (1, 0, 0), (0, 0, 1), (0, 1, 0))),
    ]


def kerf_test(t):
    """Two 40 x 20 combs with 5 fingers, 6 mm wide, that mate across a corner."""
    L, H, n = 40.0, 20.0, 5
    a = outline(L, H, [(0, L, 0)], flat(H), edge_comb(L, t, n, True), flat(H))
    b = outline(L, H, [(0, L, 0)], flat(H), edge_comb(L, t, n, False), flat(H))
    return [Part("kerf-test-a", L, H, a), Part("kerf-test-b", L, H, b)]


def edge_comb(L, t, n, owns_even):
    return [(a, b, 0.0 if (i % 2 == 0) == owns_even else t) for i, (a, b) in enumerate(segments(0.0, L, n))]


def text_path(s, x, y_mid, h, spacing=0.0):
    """Glyph outlines (model coords, v up) as one path string, left aligned."""
    from fontTools.ttLib import TTFont
    from fontTools.pens.svgPathPen import SVGPathPen
    from fontTools.pens.transformPen import TransformPen
    font = TTFont(FONT)
    gs, cmap, hmtx = font.getGlyphSet(), font.getBestCmap(), font["hmtx"]
    k = h / font["OS/2"].sCapHeight
    base, parts, x0 = y_mid - h / 2, [], x
    for c in s:
        pen = SVGPathPen(gs)
        gs[cmap[ord(c)]].draw(TransformPen(pen, (k, 0, 0, k, x0, base)))
        parts.append(pen.getCommands())
        x0 += hmtx[cmap[ord(c)]][0] * k + spacing
    return " ".join(parts)


def build(d, with_text=True):
    parts = tray(d, "base", d.Hb, 0.0, False)
    parts += liner(d)
    parts += tray(d, "lid", d.Hl, d.Hb, True)

    floor = next(p for p in parts if p.name == "base-floor")
    gx, gy = d.t + d.neck_gap, d.t + d.neck_gap   # liner outside, on the floor's inside face
    floor.score.append([(gx, gy), (gx + d.liner_w, gy), (gx + d.liner_w, gy + d.liner_d), (gx, gy + d.liner_d), (gx, gy)])

    top = next(p for p in parts if p.name == "lid-top")
    m, cap = 10.0, 3.0
    if with_text:
        top.engrave.append(text_path("TD-4  TIMER DOCK", m, m + cap / 2, cap, spacing=0.45))
    # Line drawing of the dock with its four pucks, top right, outer line edge on the margin.
    # The lid top panel is symmetric, so the face that is up on the laser becomes the outside.
    s, lw = ICON_SCALE, ICON_LINE
    cx = d.W - m - (DOCK_W * s + lw) / 2
    cy = d.D - m - (DOCK_H * s + lw) / 2
    top.engrave.append(ring(cx, cy, DOCK_W * s, DOCK_H * s, DOCK_R * s, lw))
    for bx in (-BAY_X, BAY_X):
        for by in (-BAY_Y, BAY_Y):
            top.engrave.append(ring(cx + bx * s, cy + by * s, PUCK_W * s, PUCK_H * s, PUCK_R * s, lw))
    return parts


def rrect_path(cx, cy, w, h, r, ccw):
    """Closed rounded rectangle in model coords (v up). ccw picks the winding."""
    x0, x1, y0, y1 = cx - w / 2, cx + w / 2, cy - h / 2, cy + h / 2
    r = max(0.0, min(r, w / 2, h / 2))
    a = f" A{r:.3f} {r:.3f} 0 0 {1 if ccw else 0} "
    if ccw:
        return (f"M{x0 + r:.3f} {y0:.3f} H{x1 - r:.3f}{a}{x1:.3f} {y0 + r:.3f} V{y1 - r:.3f}{a}{x1 - r:.3f} {y1:.3f} "
                f"H{x0 + r:.3f}{a}{x0:.3f} {y1 - r:.3f} V{y0 + r:.3f}{a}{x0 + r:.3f} {y0:.3f} Z")
    return (f"M{x0 + r:.3f} {y0:.3f}{a}{x0:.3f} {y0 + r:.3f} V{y1 - r:.3f}{a}{x0 + r:.3f} {y1:.3f} "
            f"H{x1 - r:.3f}{a}{x1:.3f} {y1 - r:.3f} V{y0 + r:.3f}{a}{x1 - r:.3f} {y0:.3f} Z")


def ring(cx, cy, w, h, r, lw):
    """A rounded-rectangle line of width lw centred on the outline, as a fill (nonzero winding)."""
    return (rrect_path(cx, cy, w + lw, h + lw, r + lw / 2, True) + " " +
            rrect_path(cx, cy, w - lw, h - lw, max(0.0, r - lw / 2), False))


# ---------------------------------------------------------------- nesting and SVG

def pack(parts, sheet, kerf, margin=4.0, gap=3.0):
    """Try several guillotine heuristics; keep the one with fewest sheets, then least used length."""
    best = None
    for key in (lambda p: -p.L * p.H, lambda p: -max(p.L, p.H), lambda p: -min(p.L, p.H)):
        for split in range(4):
            for fit in range(2):
                sheets = pack_once(sorted(parts, key=key), sheet, kerf, margin, gap, split, fit)
                used = max(y + (p.L if r else p.H) for p, x, y, r in sheets[-1]["placed"])
                score = (len(sheets), used)
                if best is None or score < best[0]:
                    best = (score, sheets)
    return best[1]


def pack_once(items, sheet, kerf, margin, gap, split_rule, fit_rule):
    """Guillotine packing with 90 degree rotation. Returns sheets of placements."""
    sheets = []

    def new_sheet():
        sheets.append({"free": [(margin, margin, sheet[0] - 2 * margin, sheet[1] - 2 * margin)], "placed": []})
        return sheets[-1]

    for p in items:
        w, h = p.L + kerf + gap, p.H + kerf + gap
        best = None
        for s in sheets + [None]:
            if s is None:
                s = new_sheet()
            for i, (fx, fy, fw, fh) in enumerate(s["free"]):
                for rot, (iw, ih) in ((False, (w, h)), (True, (h, w))):
                    if iw <= fw + gap and ih <= fh + gap:
                        score = min(fw - iw, fh - ih) if fit_rule == 0 else fw * fh - iw * ih
                        if best is None or score < best[0]:
                            best = (score, s, i, rot, iw, ih)
            if best:
                break
        _, s, i, rot, iw, ih = best
        fx, fy, fw, fh = s["free"].pop(i)
        s["placed"].append((p, fx, fy, rot))
        horizontal = [fw - iw < fh - ih, fw - iw >= fh - ih, True, False][split_rule]
        if horizontal:
            s["free"] += [(fx + iw, fy, fw - iw, ih), (fx, fy + ih, fw, fh - ih)]
        else:
            s["free"] += [(fx + iw, fy, fw - iw, fh), (fx, fy + ih, iw, fh - ih)]
        s["free"] = [f for f in s["free"] if f[2] > 1 and f[3] > 1]
    return sheets


def fmt(pts):
    return "M" + " L".join(f"{x:.3f} {y:.3f}" for x, y in pts) + " Z"


def sheet_svg(title, sheet, placed, kerf):
    k = kerf / 2
    out = [f'<?xml version="1.0" encoding="UTF-8"?>',
           f'<svg xmlns="http://www.w3.org/2000/svg" width="{sheet[0]}mm" height="{sheet[1]}mm" '
           f'viewBox="0 0 {sheet[0]} {sheet[1]}">',
           f'  <title>{title}</title>']
    for p, x, y, rot in placed:
        # local (u, v up) -> sheet: shift by k so the grown outline starts at the slot corner
        if rot:  # u runs down the sheet, v across: a quarter turn, not a mirror
            tf = f"matrix(0 1 1 0 {x + k:.3f} {y + k:.3f})"
        else:
            tf = f"translate({x + k:.3f} {y + k + p.H:.3f}) scale(1 -1)"
        out.append(f'  <g id="{p.name}" transform="{tf}">')
        for pl in p.score:
            pts = " ".join(f"{a:.3f},{b:.3f}" for a, b in pl)
            out.append(f'    <polyline points="{pts}" fill="none" stroke="#0000FF" stroke-width="0.1"/>')
        for s in p.engrave:
            out.append(f'    <path d="{s}" fill="#000000" stroke="none"/>')
        out.append(f'    <path d="{fmt(offset(p.poly, k))}" fill="none" stroke="#FF0000" stroke-width="0.1"/>')
        out.append('  </g>')
    out.append('</svg>\n')
    return "\n".join(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--t", type=float, default=2.75,
                    help="measured ply thickness, mm (default 2.75, stock is 2.7-2.8)")
    ap.add_argument("--foam", type=float, default=5.0,
                    help="thickest EVA layer, mm (default 5.0, stock is 4.9-5.0). Base and lid hold 2 layers each")
    ap.add_argument("--kerf", type=float, default=0.15, help="laser kerf, mm (default 0.15)")
    ap.add_argument("--sheet", nargs=2, type=float, default=[304.8, 457.2], metavar=("W", "H"),
                    help="ply sheet, mm (default 12 x 18 in)")
    ap.add_argument("--out", type=Path, default=HERE)
    a = ap.parse_args()

    d = Dims(t=a.t, foam_t=a.foam)
    parts = build(d) + kerf_test(d.t)
    test = [p for p in parts if p.name.startswith("kerf-test")]
    box = [p for p in parts if not p.name.startswith("kerf-test")]
    sheets = pack(box, a.sheet, a.kerf)
    for f in a.out.glob("box-sheet-*.svg"):
        f.unlink()
    for i, s in enumerate(sheets, 1):
        name = a.out / f"box-sheet-{i}.svg"
        name.write_text(sheet_svg(f"Gift box sheet {i}/{len(sheets)}, 3 mm basswood, 1:1 "
                                  f"(red cut, blue score, black engrave), t={d.t} kerf={a.kerf}",
                                  a.sheet, s["placed"], a.kerf))
        print(name, ", ".join(p.name for p, *_ in s["placed"]))
    kt = pack(test, (100.0, 35.0), a.kerf)
    (a.out / "box-kerf-test.svg").write_text(
        sheet_svg(f"Kerf test, 3 mm basswood (red cut), t={d.t} kerf={a.kerf}", (100.0, 35.0), kt[0]["placed"], a.kerf))
    print(a.out / "box-kerf-test.svg")
    print(f"outside {d.W:.1f} x {d.D:.1f} x {d.Hb + d.Hl:.2f} mm (base {d.Hb:.2f}, lid {d.Hl:.2f})")
    print(f"tray inside {d.in_w:.1f} x {d.in_d:.1f}, liner inside {d.foam_w:.1f} x {d.foam_d:.1f}, "
          f"liner {d.liner_h:.1f} tall, neck {d.neck:.1f}")
    print(f"inside height {d.base_h + d.lid_h:.2f}: floor foam {a.foam} + dock 15 + pucks 13.5 "
          f"+ lid top foam {a.foam}, no squeeze")
    print(f"foam: python3 foam_svg.py --box {d.foam_w:.1f} {d.foam_d:.1f} --lid {d.in_w:.1f} {d.in_d:.1f}")


if __name__ == "__main__":
    main()
