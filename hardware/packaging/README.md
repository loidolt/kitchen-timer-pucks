# Gift box

A laser-cut basswood box with a 5 mm EVA foam insert. The fridge dock ships with all four pucks docked on it.
Two foam layers in the base and two in the lid. In each pair, the layer against the wood covers the whole surface, and the layer on top of it indexes the parts sideways.

| File | Use |
|------|-----|
| `box-sheet-1.svg` | every box part, nested on one 12 × 18 in (304.8 × 457.2 mm) sheet of 3 mm basswood ply |
| `box-kerf-test.svg` | two 40 × 20 mm finger combs. Cut these first and set the kerf from how they fit |
| `box_svg.py` | rebuilds the box files from the measured ply and foam thickness, the kerf and the sheet size |
| `foam-1-base-floor.svg` … `foam-4-lid-top.svg` | the four foam layers |
| `foam_svg.py` | rebuilds the foam files |

# Inside

From the base floor up (mm):

| Layer | Height | File | Size | Does |
|-------|--------|------|------|------|
| 1 | 0–5 | `foam-1-base-floor.svg` | 140 × 155 | covers the floor, under the dock |
| 2 | 5–10 | `foam-2-base-dock.svg` | 140 × 155 | dock cutout: indexes the bottom 5 mm of the dock |
| — | 10–28.5 | | | open. The dock rises to 20, the pucks to 33.5 |
| 3 | 28.5–33.5 | `foam-3-lid-pucks.svg` | 146 × 161 | puck holes: index the top 5 mm of the pucks |
| 4 | 33.5–38.5 | `foam-4-lid-top.svg` | 146 × 161 | covers the lid, over the pucks |

- **Base and lid:** layers 1–2 sit in the base inside the liner. Layers 3–4 are glued into the lid and fill the lid tray.
- **No squeeze:** the box is a gift box, not a shipping box, so nothing is compressed.
  The stack through a puck is 5 + 15 + 13.5 + 5 = 38.5 mm, and the box is 38.5 mm inside, sized for the thickest foam (5.0).
  With 4.9 mm foam the pucks have 0.2 mm of play. The foam layers locate the dock and pucks sideways.
- **Dock cutout:** the dock outline (108.8 × 124) plus 0.2 mm a side, R4.2 corners.
- **Puck holes:** the dock's puck pocket (38.4 × 46, R6.9) at the same centres (x ±28.2, y ±28).
  The layout is symmetric both ways, so it lines up with the dock when the lid closes.
- **Unboxing:** lift the lid, then lift the dock out by its sides, pucks and all. It stands 10 mm above the foam.

**Gluing:** glue layer 2 onto layer 1, and layer 3 onto layer 4, with contact cement or spray adhesive. Glue the 3–4 stack into the lid, puck holes facing down.

# Wood box

A clamshell with a neck. The base tray and the lid tray have the same outer size, so the closed box reads as one slab with a thin seam line, 25.75 mm up from the bottom.
A liner ring glued inside the base stands 4 mm above the base rim and locates the lid. Finger joints at every corner. The lid top carries `TD-4  TIMER DOCK` (bottom left) and a 1:4 line drawing of the dock with its four pucks (top right, 27.6 × 31.4 mm, 0.4 mm line), both engraved.
The drawing uses the real outlines: the dock at 108.8 × 124 R4 and the puck cases at 37.6 × 45.2 R6.5, in their bays.

**Outside: 151.5 × 166.5 × 44.0 mm** (base 25.75, lid 18.25), for 2.7–2.8 mm ply (built at 2.75) and 4.9–5.0 mm foam (built at 5.0).

| | Size (mm) |
|---|---|
| Liner inside (base foam) | 140 × 155 |
| Liner outside | 145.5 × 160.5, 27 tall, standing on the base floor |
| Tray inside (base and lid) | 146 × 161. That leaves 0.25 mm clearance all round between the neck and the lid |
| Inside height, base floor to lid top | 38.5 = base 23 + lid 15.5 |
| Neck top | 27, 1.5 mm under the lid foam |

## Laser (xTool P3)

The files use three colours. Set one layer for each in XCS:

| Colour | Operation | What |
|--------|-----------|------|
| red `#FF0000` | cut | every part outline |
| blue `#0000FF` | score | the liner outline on the base floor (inside face) |
| black `#000000` | engrave (fill) | the lid text and the dock drawing. Its lines are 0.4 mm filled bands, so they engrave like the text |

1. **Thicknesses:** the files are built for the current stock, 2.7–2.8 mm ply (at 2.75) and 4.9–5.0 mm foam (at 5.0). Rebuild only if the stock changes:
   ```bash
   uv run --with fonttools python box_svg.py --t 2.75 --foam 5.0 --kerf 0.15
   ```
   - The ply thickness sets the finger depth, the liner lengths and the neck clearance. Between 2.7 and 2.8 the neck clearance stays at 0.15–0.35 mm a side, and the joints check clean.
   - `--foam` is the thickest foam layer. It sets the lid height (2 × foam + 5.5); the base stays 23 inside.
2. **Kerf test:** cut `box-kerf-test.svg` from the spare strip at the bottom of the sheet and push the two combs together.
   - Loose or falls apart: raise `--kerf` by 0.03.
   - Needs a mallet: lower it by 0.03.
   - A firm hand press is right.
3. **Cut `box-sheet-1.svg`**, with the good face of the ply up.
   - The engraving lands on the face that is up. The lid top is symmetric, so that face becomes the outside of the lid.
   - The score lands on the floor's face that is up. That face goes inside.

The parts are kerf compensated: outlines grow by kerf/2, so slots and tabs come out at their drawn size.

## Assembly

1. **Base tray:** glue the four base walls (25.75 tall) together around the floor, score line up.
   The front and back walls are the 151.5 mm ones; they own the corner fingers. Check it is square before the glue sets.
2. **Liner:** glue the two 160.5 mm strips and the two 140 mm strips into a ring. The long strips run full length and the short ones sit between them.
   Glue it to the base floor on the score line. The 0.25 mm gap to the walls should be even all round.
3. **Lid tray:** glue the four lid walls (18.25 tall) around the lid top, engraved face out. Test it on the neck before the glue sets.
4. **Sand** the neck's outside edge lightly if the lid is tight.
5. **Finish:** a wipe-on oil or a matte water-based clear coat. Keep it thin on the neck and inside the lid rim, or the fit tightens.

# Cutting the foam

- CO₂ cuts EVA well. Run a test square first: too much power melts and rounds the edges.
- Ventilate well. EVA gives off acrid fumes when cut.
- Cut each layer in one pass if you can. A second pass widens the kerf.
- Kerf: a 0.2 mm default. The outer outline grows by kerf/2 and the holes shrink by kerf/2. To rebuild:
  ```bash
  python3 foam_svg.py --box 140 155 --lid 146 161 --kerf 0.2
  ```
  `--box` is the liner inside and `--lid` the lid tray inside; `box_svg.py` prints both.

# Unverified

- **Ply kerf and joint fit:** 0.15 mm is a guess. The kerf test settles it.
- **EVA kerf:** 0.2 mm is a guess. Cut a 20 mm test square, measure it and set `--kerf`.
- **Puck fit in the holes:** the holes use the dock pocket size, which already has clearance round the puck. If the pucks rattle, set `PUCK_CLEAR` in `foam_svg.py` to -0.2.
- **Lid grip:** the seam is flush and nothing sticks out, so you open the lid by gripping its 18.25 mm sides. Sand the neck until the lid lifts off cleanly.
