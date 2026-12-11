"""Make the 1:1 laser cut files for the gift box's 5 mm EVA foam insert.

The box ships the fridge dock with all four pucks docked on it. Two layers
in the base and two in the lid. In each pair, the layer against the wood
covers the whole surface and the layer above it indexes the parts sideways:

  1-base-floor   solid sheet on the box floor, under the dock
  2-base-dock    dock cutout; holds the bottom 5 mm of the dock
  3-lid-pucks    four puck holes; caps the top 5 mm of the pucks
  4-lid-top      solid sheet against the inside of the lid

Stack through a puck: 5 + 15 (dock) + 13.5 (puck) + 5 = 38.5 mm, and the wood
box is 38.5 inside: no squeeze (a gift box, not a shipping box). There is open
air between the base and lid foam. The base foam fits inside the box's liner (--box); the lid foam fills
the lid tray, which is wider by the liner wall and its clearance (--lid).

Dock and puck sizes match fridge-dock.sc (mm, origin at the dock centre).
The puck layout is symmetric in X and Y, so it lines up with the lid closed.

All cut lines are red #FF0000 hairlines. Kerf compensation grows the outer
outline and shrinks the holes by kerf/2, so the parts come out at size.

Usage:
  python foam_svg.py [--box W H] [--lid W H] [--kerf K] [--out DIR]
"""
import argparse
from pathlib import Path

# fridge-dock.sc
DOCK_W, DOCK_H, DOCK_R = 108.8, 124.0, 4.0
PW, PH, POCKET_R = 38.4, 46.0, 6.9  # the dock's puck pocket, puck plus clearance
GAP_X, GAP_Y, M_BOT = 18.0, 10.0, 11.0
PITCH_X, PITCH_Y = PW + GAP_X, PH + GAP_Y
BX = [-PITCH_X / 2, PITCH_X / 2]
BY1 = -DOCK_H / 2 + M_BOT + PH / 2
BY = [BY1, BY1 + PITCH_Y]

DOCK_CLEAR = 0.2  # per side, so the dock drops in without tearing the foam
PUCK_CLEAR = 0.0  # pocket size already has clearance round the puck
OUTLINE_R = 1.0   # box corners are near square


def rrect(cx, cy, w, h, r):
    r = max(0.0, min(r, w / 2, h / 2))
    x, y = cx - w / 2, -(cy + h / 2)  # model Y up -> SVG Y down
    return (f'<rect x="{x:.3f}" y="{y:.3f}" width="{w:.3f}" height="{h:.3f}" '
            f'rx="{r:.3f}" ry="{r:.3f}"/>')


def svg(title, w, h, shapes):
    body = "\n    ".join(shapes)
    return f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="{w:.3f}mm" height="{h:.3f}mm" viewBox="{-w/2:.3f} {-h/2:.3f} {w:.3f} {h:.3f}">
  <title>{title}</title>
  <g id="cut" fill="none" stroke="#FF0000" stroke-width="0.1">
    {body}
  </g>
</svg>
'''


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--box", nargs=2, type=float, default=[140.0, 155.0], metavar=("W", "H"),
                    help="inside of the box's liner, mm (default 140 155)")
    ap.add_argument("--lid", nargs=2, type=float, default=[146.0, 161.0], metavar=("W", "H"),
                    help="inside of the lid tray, mm (default 146 161, from box_svg.py)")
    ap.add_argument("--kerf", type=float, default=0.2, help="laser kerf in EVA, mm (default 0.2)")
    ap.add_argument("--out", type=Path, default=Path(__file__).parent)
    a = ap.parse_args()
    bw, bh = a.box
    lw, lh = a.lid
    k = a.kerf / 2

    # The canvas is the box inside; the outer cut sits kerf/2 outside it.
    def outline(w, h):
        return rrect(0, 0, w + 2 * k, h + 2 * k, OUTLINE_R + k)

    dw, dh = DOCK_W + 2 * DOCK_CLEAR - 2 * k, DOCK_H + 2 * DOCK_CLEAR - 2 * k
    dock = rrect(0, 0, dw, dh, DOCK_R + DOCK_CLEAR - k)
    pucks = [rrect(x, y, PW + 2 * PUCK_CLEAR - 2 * k, PH + 2 * PUCK_CLEAR - 2 * k,
                   POCKET_R + PUCK_CLEAR - k) for y in BY for x in BX]

    n = "5 mm EVA, 1:1 (red = cut)"
    files = {
        "foam-1-base-floor.svg": (f"Foam 1/4 base floor, {n}", bw, bh, [outline(bw, bh)]),
        "foam-2-base-dock.svg": (f"Foam 2/4 base dock cutout, {n}", bw, bh, [outline(bw, bh), dock]),
        "foam-3-lid-pucks.svg": (f"Foam 3/4 lid puck holes, {n}", lw, lh, [outline(lw, lh)] + pucks),
        "foam-4-lid-top.svg": (f"Foam 4/4 lid top, {n}", lw, lh, [outline(lw, lh)]),
    }
    a.out.mkdir(parents=True, exist_ok=True)
    for old in a.out.glob("foam-*.svg"):
        old.unlink()
    for name, (title, w, h, shapes) in files.items():
        (a.out / name).write_text(svg(title, w + 2 * k, h + 2 * k, shapes))
        print(a.out / name)

    for name, w, h in [("dock", DOCK_W, DOCK_H), ("box", bw, bh), ("lid", lw, lh)]:
        print(f"{name}: {w} x {h}")
    print(f"dock wall each side: {(bw - DOCK_W) / 2:.1f} x {(bh - DOCK_H) / 2:.1f} mm")


if __name__ == "__main__":
    main()
