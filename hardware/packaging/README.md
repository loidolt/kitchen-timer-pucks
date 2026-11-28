# Gift box foam insert

A paper box with a 5 mm EVA foam insert for the fridge dock, with all four pucks docked on it.
The base foam holds the dock. The lid foam caps the pucks, so nothing moves when the lid is closed.

## Box size

**Inside: 140 × 155 mm, 38.5–39 mm deep** (base and lid together, with the lid closed).

| Layer (bottom up) | File | Thickness | Top at |
|-------------------|------|-----------|--------|
| Base floor | `foam-1-base-floor.svg` | 5 | 5 |
| Dock cutout, holds the bottom 5 mm of the dock | `foam-2-base-dock.svg` | 5 | 10 |
| Dock (15) + pucks (13.5), less the 5 mm the lid foam caps | — | 23.5 | 33.5 |
| Puck reliefs, cap the top 5 mm of the pucks | `foam-3-lid-pucks.svg` | 5 | 33.5 |
| Lid top | `foam-4-lid-top.svg` | 5 | 38.5 |

The foam only touches the bottom 5 mm of the dock and the top 5 mm of the pucks, so there is an 18.5 mm open band between the base foam and the lid foam.
At 38.5 mm the foam just touches. Use 39 mm for a little squeeze.

The dock is 108.8 × 124 mm, which leaves a foam wall of about 15.5 mm on each side. Below about 10 mm the cutout layer gets floppy.

## Cut files

All files are 1:1, in mm, and centred on the dock centre. Red hairlines are cut lines.

- **Dock cutout:** the dock outline plus 0.2 mm each side, with R4.2 corners.
- **Puck reliefs:** the dock's puck pocket (38.4 × 46, R6.9) at the same centres (x ±28.2, y ±28).
  The layout is symmetric both ways, so it lines up with the dock when the lid closes.
- **Kerf:** a 0.2 mm default. The outer outline grows by kerf/2 and the holes shrink by kerf/2, so the parts come out at size.

Rebuild them for your real box (measure the inside with calipers) or your measured kerf:

```bash
python3 foam_svg.py --box 140 155 --kerf 0.2
```

A telescoping lid is bigger inside than the base. Measure it and pass `--lid W H` so the lid layers fill it.

## Cutting (xTool P3)

- EVA cuts well with CO₂. Run a test square first: too much power melts and rounds the edges.
- Ventilate well. EVA gives off acrid fumes when cut.
- Cut each layer in one pass if you can. A second pass widens the kerf. If you need two passes, measure the kerf and regenerate.
- Glue layer 2 onto layer 1, and layer 3 onto layer 4, with contact cement or spray adhesive. Glue the lid stack into the lid, puck reliefs facing down.

## Unverified

- **EVA kerf:** 0.2 mm is a guess. Cut a 20 mm test square, measure it and set `--kerf`.
- **Real foam thickness:** "5 mm" EVA is often 4.5–5.5 mm. Each layer that is thinner or thicker changes the box depth by the same amount.
- **Puck fit in the reliefs:** the reliefs use the dock pocket size, which already has clearance round the puck. If the pucks rattle, lower `PUCK_CLEAR` in `foam_svg.py` to a negative value, for example -0.2.
