# Puck enclosure parts

- [Puck back cover](#puck-back-cover-pogo--magnets--502025-cell): replaces the stock Waveshare back cover
- [Fridge dock](#fridge-dock-2x2-magnetic): holds four pucks flat on the fridge door and charges them

# Puck back cover (pogo + magnets + 502025 cell)

This replaces the stock back cover of the Waveshare ESP32-S3-Touch-AMOLED-1.8 black case.

| File | Use |
|------|-----|
| `puck-back-cover.3mf` | print. The flat outer face goes on the bed and the bosses point up |
| `puck-back-cover.step` | CAD exchange |
| `puck-back-cover.sc` | SolidCraft source with parameters. It contains Waveshare's board STEP for clearance checks, which is why it is 9 MB |

Coordinates are those of Waveshare's 3D model (`ESP32-S3-Touch-AMOLED-1.8-3D.zip` on their wiki):
display front at z = 0, PCB back at z = -7.4, cover outer face at z = -`puck_t`.
X runs across the short side. +X is the USB-C/button side.

## What it holds

- **Pogo connector, flat-contact half** (Ø12 body, 5 mm deep, Ø13.5 × 0.8 flange), centred at (1, 12.5).
  Its face sits flush with the outer face and the flange drops into a Ø13.8 × 0.8 seat. Glue it in with epoxy.
  Trim the solder tails to about 1.2 mm and solder the wires on from the side. This is required, not optional: the full 2.4 mm tails come within 0.9 mm of the PCB,
  and a 1.0 mm tall part (`PRT0002 (2)`, at X 4.3…5.5, Y 9.5…13.5) sits under the +X edge of the connector, where full-length tails would touch it. Trimmed tails clear it by 1.1 mm.
  Put a strip of Kapton tape on the PCB over that area before closing the cover.
  The center pin and ring contact make the connection work at any rotation.
- **Two 6 × 3 mm magnets**, ±11.5 mm along X from the pogo centre, in Ø6.2 × 3.1 pockets that open toward the inside of the case.
  A 0.6 mm skin stays on the outside. Glue the magnets in. All puck magnets should face the same pole outward, and the base magnets the opposite pole.
- **502025 LiPo** (5 × 20 × 25), in a 0.7 mm locating recess on the +X side, centred at (4.3, -5.8).
  Its top is 0.9 mm below the tallest part above it (`PRT0001`), 1.6 mm below the SOT-23 and 1.9 mm below the rest. That is the cell's room to swell.
  The cell's -X end is 0.24 mm short of the MX1.25 connector body in X, and the connector hangs 0.6 mm lower than the cell top, so the cell cannot slide under it.
  The wires leave at the -X end, next to the MX1.25 connector. Cover the cell top with Kapton tape where it faces `PRT0001` and the SOT-23 leads.
- **4 screw bosses** at (±12, ±18), over the PCB's corner holes. They have Ø2.0 clearance holes and Ø3.8 × 1.8 head recesses.
  Boss tops end 1.0 mm (`boss_gap`) short of the PCB back, so the cover seats on the case rim and not on the bosses.

The puck becomes about 16.5 mm thick, compared with 15.0 mm stock. The outer edge has a 0.6 mm chamfer, like the dock.

## Check before printing (calipers)

These values are estimates. The board STEP does not include the case.

| Parameter | Default | Measure |
|-----------|---------|---------|
| `case_h` | 14.0 | height from the case front face to the rim where the back cover sits |
| `puck_t` | 16.5 | keep it at least `case_h + 1.9`. Below 16.5 the cell loses its 0.9 mm of swell room; 15.9 leaves 0.3 mm |
| `Rc` | 6.5 | plan corner radius of the case |
| `scr_x`, `scr_y` | 12, 18 | half the spacing between screw centres (read from the PCB holes) |
| `scr_d`, `head_d`, `head_h` | 2.0, 3.8, 1.8 | stock screw thread and head diameters, and the head recess depth |
| `boss_gap` | 1.0 | raise it if the brass inserts/standoffs stand proud of the PCB |
| `bat_l`, `bat_w` | 25.6, 20.4 | the real cell including its protection board and tape. Over 25.5 mm long it meets the MX1.25 connector |
| cell thickness | 5.0 | each 0.1 mm over 5.0 takes 0.1 mm off the 0.9 mm swell gap. Raise `puck_t` to keep at least 0.5 mm |
| stock screws | — | length under the head. The head seat is 7.3 mm from the PCB back, so the screw needs 7.3 mm plus its thread engagement |
| MX1.25 plug | — | which way the socket opens, and how far the plug and its wires stick out toward the cell |

FDM notes: the outer face prints on the bed, so elephant foot narrows the Ø12.2 pogo hole right where the connector face must sit flush.
Turn on elephant-foot compensation (about 0.15 mm) or ream the hole.

The speaker is not in Waveshare's model. It sits in the PCB cutout at about X -14…-5, Y 1…10.
The left magnet boss rises to z -12.8 there, the edge of the pogo boss to z -10.7, and the cell's corner (X -8.2…-5, Y 1…4.2) to z -10.3.
So the speaker may stand at most 2.9 mm proud of the PCB back over the cell corner, 3.3 mm at the pogo boss and 5.4 mm at the magnet boss. Measure it.

# Fridge dock (2×2, magnetic)

A flat plate for the upper corner of the fridge door. Four pucks stick to its face, and the USB-C cable leaves from the top edge.
It measures 108.8 × 124 × 15 mm. With pucks on it, the stack stands 28.5 mm off the door.

## Look

The dock takes its cues from teenage engineering: a flat slab with crisp R4 plan corners and a 0.6 mm chamfer on the front edge, the pocket rims and the lid's fridge-side edge.
Four countersunk M3 screws show in the front corners. The plate is grey, the 3 mm lid is a white band, and each bay has a dot in that puck's accent colour.
Labels and spec text are laser-marked (`fridge-dock-laser.svg`), not printed.

## Room to grab a puck

- **Between columns:** an 18 mm gap (`gap_x`), so one finger fits beside each puck. The outer sides open past the plate edge.
- **Between rows:** a 10 mm gap (`gap_y`).
- **Grip:** each puck stands 13.5 mm proud of the face, which is enough to pinch it by its sides.

Every bay position follows `pw`, `ph`, `gap_x`, `gap_y` and the margins (`m_side`, `m_bot`, `m_top`). The plate size `W`/`H` is computed from them.
`fridge-dock.sc` also has four `Proxy_Puck` stand-ins (full puck size) for checking clearance. They are not in the exports.

| File | Use |
|------|-----|
| `fridge-dock-front.3mf` | the grey front plate plus 4 accent dots as separate parts. Print it face up |
| `fridge-dock-lid.3mf` | the white 3 mm back lid. Print it with the fridge side down |
| `fridge-dock.step` | all dock parts |
| `fridge-dock.sc` | SolidCraft source. It also contains two imported puck covers, used for the fit check |
| `fridge-dock-laser.svg` | 1:1 laser artwork for the front face. Black is engrave, red is a guide only |
| `tools/laser_svg.py` | rebuilds the SVG: `uv run --with fonttools python tools/laser_svg.py ../../assets/fonts/BarlowCondensed-SemiBold.ttf fridge-dock-laser.svg` |

## Printing

- **Front plate:** print it face up. The puck pockets are on top. Everything else (pogo recesses, magnet holes, wire channels, USB-C pocket, insert holes) opens from the bed side, so no supports are needed. The widest bridge is the 12 mm ceiling of the USB-C pocket.
- **Accent dots:** with an AMS, assign the dot parts the puck accent colours: 01 orange `#FF6A12`, 02 cyan `#8BD5EE`, 03 lilac `#AE96D4` (Bambu PLA Matte Lilac Purple 11700), 04 green `#3F8E43`. These match the back-cover filaments. Without one, print the dots separately and glue them in, or paint them.
- **Lid:** print it in white, fridge side down. Together with the grey plate it gives a two-tone look. The 4 corner insert bosses point up, and the fridge side has no holes.

## Laser marking (xTool P3)

`fridge-dock-laser.svg` holds the bay numbers 01–04 (Barlow Condensed, the puck UI font), `USB-C 5V ⎓` over the cable exit, `TD-4 TIMER DOCK` along the bottom, and hairline ticks at each puck's centre height.
The text is already converted to outlines, so no font needs to be installed.

1. In XCS, set the red layer (plate outline, pockets, screws, dots) to **ignore / no output**. Use it only to line up on the camera view. Engrave the black layer.
2. Lay the printed plate face up and align the red outline to it.
3. PLA marks with low contrast. Run a small power/speed test grid on a scrap print first.
   For crisp dark marks: cover the face with masking tape, engrave through the tape, wipe dark paint into the marks, then peel the tape.

## Assembly

1. **Pogo, spring-pin half:** press one into each bay from the back. The flange sits against the step in the Ø14 recess, and the body face ends flush with the pocket floor. Glue it with epoxy.
2. **Puck magnets (6×3):** push them into the 8 holes next to the pogos, all the way to the top (0.6 mm skin under the pocket floor), and glue them.
   The holes are 8.4 deep, so you can stack two magnets for more hold.
   The face pole must attract the puck's magnets: test each one against a puck before the glue sets.
3. **Wiring:** wire the four pogos in parallel, in the channels, to the USB-C pigtail that sits in the top pocket.
   Use the same pin for +5 V on every pogo, and the matching contact on every puck (for example, centre = +5 V, ring/offset pin = GND).
   **Check that the pigtail has CC pull-down resistors (5.1 kΩ).** If it doesn't, a USB-C charger will supply no power. A USB-A to C cable will still work.
   Glue the pigtail body into its pocket (hot glue or epoxy): nothing else takes the push of plugging a cable in.
   Recommended: a 1.1 A-hold resettable fuse (PTC) in the +5 V lead. It sits in the 9 × 14 × 4 mm fuse pocket halfway up the trunk channel. The spring pins are live and exposed, and a steel fridge magnet dropped into an empty bay will bridge them.
4. **Fridge magnets:** put 14 × 6×3 magnets in the lid's pockets (0.4 mm skin on the fridge side): four down each side and six behind the bays. They poke 0.4 mm up into Ø7.0 × 0.7 recesses in the plate.
   The six behind the bays are there for grip. Leave them empty only if the dock holds on your door without them.
5. **Lid inserts:** melt 4 M3 heat-set inserts (5.7 mm long, Ruthex/CNC Kitchen style) into the lid's corner bosses. The bosses are Ø8 × 4.6 mm and the holes Ø4.0 × 7.0 deep, leaving a 0.6 mm skin on the fridge side.
   Each insert sits flush with its boss top. For a different insert, change `insert_hole_d` / `insert_depth`.
   Press on a flat, heat-proof surface so the 0.6 mm skin stays flat, and keep the insert square. The boss wall is 2.0 mm.
6. **Close up:** set the plate on the lid. The bosses drop into Ø8.8 recesses in the plate's back (0.4 mm clearance all round, to allow for bulge and elephant foot). The screws locate the two parts.
7. **Face screws:** fit 4 × M3 × 14 countersunk screws (ISO 10642 / DIN 7991; black or stainless Torx looks most TE) from the front. They sit in Ø6.6 × 90° countersinks, 6 mm in from each edge (`scr_in`).
   Each screw takes the full length of its insert. The tip ends 0.9 mm below the insert and 0.4 mm above the skin.
   The hole is 1.3 mm deeper than the insert, which is room for the plastic the insert pushes down, but the screw tip reaches into that space.
   Test one corner first. If a screw goes tight with the plate still loose, use M3 × 12 (3.6 mm of thread in the insert) or file 1.5 mm off the tip. Do not force it: it will push through the fridge-side skin.

## Holding force (estimates, not measured)

Assumptions: a 6×3 N35–N42 disc pulls about 1 kg on thick steel; a puck weighs about 45 g (not weighed); each spring pin pushes 60–100 g.

- **Pucks:** two magnet pairs across a 1.2 mm gap (0.6 mm skin each side) pull roughly 0.3 kg each, 0.6 kg together. Two spring pins push back 0.1–0.2 kg, leaving about 0.4 kg (4 N) of clamp, plus the pogo's own ring magnets.
  The 3.0 mm pocket lip carries the weight. The 0.6 mm chamfers on the pocket rim and on the cover edge leave 1.8 mm of it working.
  A door swung open against its stop at 10 g pulls about 4.4 N on a puck, which is the whole margin.
  **Stack two magnets in each dock hole** (16 instead of 8; the holes are 8.4 mm deep) to gain roughly 40%.
- **Dock:** printed parts about 130–215 g depending on infill, plus four pucks, magnets and wiring: about 350–400 g.
  Fourteen 6×3 magnets through 0.4 mm of plastic onto a thin door skin pull roughly 0.3 kg each, 4.2 kg (41 N) together.
  With friction 0.2–0.3 that holds 8–12 N against 3.4–3.9 N of weight: a margin of 2–3.5×, and about 1.6–2.5× while a puck is being pulled off (that takes 7–10 N off the clamp).
  With only the eight side magnets the margin is 1.2–2×. Peel is not the problem (over 10× margin about the bottom edge).
  Test on the real door with four pucks. If it still creeps, add a thin non-slip film to the lid.
- **Upside-down puck:** the magnets and the connector sit 12.1 mm above centre, so a puck docked upside down has no magnet hold and the spring pins push it out of the pocket. It will fall.

## Unverified

- **Lid inserts and M3 × 14 screws:** whether a screw bottoms on displaced plastic. Test one corner.
- **USB-C pigtail size:** the pocket is 12 × 10.5 × 7.5 mm and the slot 9.2 × 3.6 mm. Measure your pigtail and change `UsbPocket` / `UsbSlotSketch` if they differ.
- **Spring-pin pogo half:** sizes come from the drawing (Ø12 × 4 body, Ø13.5 flange, 3 mm tails). Check one before gluing.
- **Spring-pin travel:** the puck's back sits on the pocket floor, so the pins must compress fully flush. If they bottom out first, the puck rocks on them. Check with one pair.
- **Magnet pull, puck weight, door friction:** every number under "Holding force".
- **Cell size:** see the cover's caliper table. The model has 0.9 mm above the cell and 0.24 mm at its -X end.
- **Stock cover screws:** long enough for the new head seat, or not.
- **Speaker height** behind the PCB: at most 2.9 mm over the cell corner.
- **Reverse polarity and live contacts:** nothing in the model stops the offset spring pin touching a puck's centre contact while the puck is slid in off-centre by one ring radius, and the puck's contacts are tied to the board's VBUS, so they are live at 5 V whenever a USB cable is plugged into the puck.
  A series Schottky diode (SS14 or similar) in each puck's +5 V lead covers both. Not yet tried.
- **Charging temperature:** the 2-wire cell has no thermistor, so the charger has no temperature cut-off. Keep the dock away from door areas that run warm, and do not charge below 0 °C.
