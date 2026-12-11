# Puck enclosure parts

- [Puck back cover](#puck-back-cover-pogo--magnets--502025-cell): replaces the stock Waveshare back cover
- [Fridge dock](#fridge-dock-2x2-magnetic): holds four pucks flat on the fridge door and charges them

# Puck back cover (pogo + magnets + 502025 cell)

This replaces the stock back cover of the Waveshare ESP32-S3-Touch-AMOLED-1.8 black case.

| File | Use |
|------|-----|
| `puck-back-cover.3mf` | print. The flat outer face goes on the bed and the tub opens upward |
| `puck-back-cover.step` | CAD exchange |
| `puck-back-cover.sc` | SolidCraft source with parameters. It contains Waveshare's board STEP for clearance checks, which is why it is 9 MB |

Coordinates are those of Waveshare's 3D model (`ESP32-S3-Touch-AMOLED-1.8-3D.zip` on their wiki):
display front at z = 0, PCB back at z = -7.4, cover outer face at z = -`puck_t`.
X runs across the short side. +X is the USB-C/button side.

## Shape

The case rim is only 3.47 mm above the PCB back (measured), so the cover is a shallow tub, like the factory back:
a 2.0 mm floor (`rim_t`), 1.6 mm walls (`wall_t`) 3.73 mm tall that stand on the case rim, and everything else down inside it.
It is 37.6 × 45.13 mm with 9.0 mm corners, matching the factory back (37.59 × 45.13, 51.44 across the diagonal), and 5.73 mm tall.
On the 10.5 mm housing that makes the puck 16.2 mm thick, compared with 15.0 mm stock. The outer edge has a 0.6 mm chamfer, like the dock.
The factory back also has an inner locating lip (42.35 × 34.78 × 0.95). This cover has none; the four screws locate it.

`case_h` is 10.87, not the housing's 10.5: it is the rim's position in the board model, set from the measured rim-to-PCB depth so that every clearance below is measured from the real PCB.
`puck_t` (16.6) is likewise the outer face in board-model coordinates.

## What it holds

- **Pogo connector, flat-contact half** (Ø12 body, 4.21 mm from flange to face, Ø13.5 × 0.8 flange), centred left to right, 12.5 mm above the cover's centre (`pogo_x` 0, `pogo_y` 12.5).
  Its face sits flush with the outer face and the flange drops into a Ø13.8 × 0.8 seat, 4.2 mm in (`pogo_seat`), on a boss that rises 3.0 mm from the floor. Glue it in with epoxy.
  The 2.05 mm solder pins end 2.15 mm from the PCB and 1.15 mm from a 1.0 mm tall part (`PRT0002 (2)`, at X 4.3…5.5, Y 9.5…13.5). Solder the wires on from the side and keep the joints low.
  Put a strip of Kapton tape on the PCB over that area before closing the cover.
  The center pin and ring contact make the connection work at any rotation.
- **Two 6 × 3 mm magnets**, ±11.5 mm along X from the pogo centre and 1.5 mm below it (`mag_dy`), in Ø6.2 × 3.1 pockets that open toward the inside of the case.
  The offset keeps them clear of the two upper screw posts. The dock's magnet holes have the same offset.
  A 0.6 mm skin stays on the outside. Glue the magnets in. All puck magnets should face the same pole outward, and the base magnets the opposite pole.
- **502025 LiPo** (5 × 20 × 25), in a 0.8 mm locating recess in the floor on the +X side, centred at (4.3, -5.0).
  Its top is 1.0 mm below the tallest part above it (`PRT0001`) and further from everything else. That is the cell's room to swell.
  A clearance cut the size of the cell pocket trims a sliver off the connector boss, so nothing presses on the cell's edge.
  The battery socket opens toward the mic, so the plug and its wires run beside the cell's -X end, not into it.
  Cover the cell top with Kapton tape where it faces `PRT0001` and the SOT-23 leads.
- **4 screw posts** at (±12, ±18), under the board's own brass standoffs, for the factory screws (4.5 mm long, head Ø3.86 × 0.78).
  The standoffs are hexagons 3.21 mm across their points and stand 0.63 mm above the case rim. Each Ø6 post stops 0.2 mm short of its standoff.
  Each has a Ø2.4 clearance hole (`scr_d`; the screws measure 2.0 mm) and a Ø4.3 head recess 3.6 mm deep from the outside. That leaves 1.3 mm of plastic under the head and about 2.2 mm of thread in the standoff.

## Check before printing (calipers)

Measured on a real unit: outline, corner radius, housing height, rim-to-PCB depth, standoff height and width, screw size, connector body and pin length, speaker height. Still estimates:

| Parameter | Default | Measure |
|-----------|---------|---------|
| `scr_x`, `scr_y` | 12, 18 | half the spacing between screw centres (read from the PCB holes) |
| `bat_l`, `bat_w` | 25.6, 20.4 | the real cell including its protection board and tape |
| cell thickness | 5.0 | each 0.1 mm over 5.0 takes 0.1 mm off the 1.0 mm swell gap. Raise `puck_t` to keep at least 0.5 mm |

FDM notes: the outer face prints on the bed, so elephant foot narrows the Ø12.2 pogo hole right where the connector face must sit flush.
Turn on elephant-foot compensation (about 0.15 mm) or ream the hole. The screw head recesses are 3.6 mm deep with a Ø2.4 hole in their ceiling; clear any sag with a 2.5 mm drill.

The speaker is not in Waveshare's model. It sits in the PCB cutout at about X -16…-5, Y 1…12 and stands 1.76 mm proud of the PCB back (measured). With the connector centred, its 2.05 mm pins end 0.39 mm short of the speaker's top and about 0.5 mm to the side of it, assuming the pins lie inside a Ø9 circle. If a real unit touches there, set `pogo_x` to 1 in the cover and add 1 mm to the X of `PogoHole`, `PogoRecess`, `MagHoleA`, `MagHoleB`, `ChanBottom` and `ChanTop` in the dock.
The nearest cover features are the cell's corner (3.0 mm from the PCB back), the connector boss (4.2 mm) and the left magnet boss (5.5 mm), so it clears all three.

# Fridge dock (2×2, magnetic)

A flat plate for the upper corner of the fridge door. Four pucks stick to its face, and the USB-C cable leaves from the top edge.
It measures 108.8 × 124 × 15 mm. With pucks on it, the stack stands 28.2 mm off the door.

## Look

The dock takes its cues from teenage engineering: a flat slab with crisp R4 plan corners and a 0.6 mm chamfer on the front edge, the pocket rims and the lid's fridge-side edge.
Four countersunk M3 screws show in the front corners. The plate is grey, the 3 mm lid is a white band, and each bay has a dot in that puck's accent colour.
Labels and spec text are laser-marked (`fridge-dock-laser.svg`), not printed.

## Room to grab a puck

- **Between columns:** an 18 mm gap (`gap_x`), so one finger fits beside each puck. The outer sides open past the plate edge.
- **Between rows:** a 10 mm gap (`gap_y`).
- **Grip:** each puck stands 13.2 mm proud of the face, which is enough to pinch it by its sides.

Every bay position follows `pw`, `ph`, `gap_x`, `gap_y` and the margins (`m_side`, `m_bot`, `m_top`). The plate size `W`/`H` is computed from them.
`fridge-dock.sc` also has four `Proxy_Puck` stand-ins (full puck size) for checking clearance. They are not in the exports. They are 16.6 mm tall, the board-model figure; the real puck is 0.4 mm shorter.

| File | Use |
|------|-----|
| `fridge-dock-front.3mf` | the grey front plate plus 4 accent dots as separate parts. Print it face up |
| `fridge-dock-lid.3mf` | the white 3 mm back lid. Print it with the fridge side down |
| `fridge-dock.step` | all dock parts |
| `fridge-dock.sc` | SolidCraft source. It also contains two imported puck covers, used for the fit check |
| `fridge-dock-laser.svg` | 1:1 laser artwork for the front face. Black is engrave, red is a guide only |
| `tools/laser_svg.py` | rebuilds the SVG: `uv run --with fonttools python tools/laser_svg.py ../../assets/fonts/BarlowCondensed-SemiBold.ttf fridge-dock-laser.svg` |

## Printing

- **Front plate:** print it face up. The puck pockets are on top. Everything else (pogo recesses, magnet holes, wire channels, USB-C pocket, insert holes) opens from the bed side, so no supports are needed. The widest bridge is the 13.3 mm ceiling of the USB-C pocket.
- **Accent dots:** with an AMS, assign the dot parts the puck accent colours: 01 orange `#FF6A12`, 02 cyan `#8BD5EE`, 03 lilac `#AE96D4` (Bambu PLA Matte Lilac Purple 11700), 04 green `#3F8E43`. These match the back-cover filaments. Without one, print the dots separately and glue them in, or paint them.
- **Lid:** print it in white, fridge side down. Together with the grey plate it gives a two-tone look. The 4 corner insert bosses and the two small USB posts point up. The fridge side has no holes, only the three shallow pad recesses.
  Those recesses face the bed, so their 9 and 14 mm ceilings print as short bridges 0.85 mm up. They come out rough; the pads cover them.

## Laser marking (xTool P3)

`fridge-dock-laser.svg` holds the bay numbers 01–04 (Barlow Condensed, the puck UI font), `USB-C 5V ⎓` over the cable exit, `TD-4 TIMER DOCK` along the bottom, and hairline ticks at each puck's centre height.
The text is already converted to outlines, so no font needs to be installed.

1. In XCS, set the red layer (plate outline, pockets, screws, dots) to **ignore / no output**. Use it only to line up on the camera view. Engrave the black layer.
2. Lay the printed plate face up and align the red outline to it.
3. PLA marks with low contrast. Run a small power/speed test grid on a scrap print first.
   For crisp dark marks: cover the face with masking tape, engrave through the tape, wipe dark paint into the marks, then peel the tape.

## Assembly

1. **Pogo, spring-pin half:** press one into each bay from the back. The flange sits against the step in the Ø14 recess, 4.0 mm below the pocket floor (`pogo_seat`; the body measures 3.99 mm flange to face), so the body face ends flush with the floor. Glue it with epoxy.
   The two halves differ: the puck half is 4.21 mm and has its own `pogo_seat` in the cover file.
2. **Puck magnets (6×3):** push them into the 8 holes next to the pogos, all the way to the top (0.6 mm skin under the pocket floor), and glue them.
   The holes are 8.4 deep, so you can stack two magnets for more hold.
   The face pole must attract the puck's magnets: test each one against a puck before the glue sets.
3. **Wiring:** wire the four pogos in parallel, in the channels, to the panel-mount USB-C socket in the top pocket (red is +5 V on the sockets used here; check with a meter).
   Use the same pin for +5 V on every pogo, and the matching contact on every puck (for example, centre = +5 V, ring/offset pin = GND).
   **Power it with a USB-A to USB-C cable.** The socket is two wires only, with no CC pull-down resistors, so a USB-C charger on a C-to-C cable will supply nothing.
   To use C-to-C later, add a 5.1 kΩ resistor from each CC pin to ground, which needs a socket that brings CC out.
   **Fitting the socket:** leave the O-ring off. Lay the socket in the pocket from the back and slide it toward the top edge until the flange meets the wall.
   The metal shell goes through the 9.4 × 3.5 slot and ends about 0.2 mm proud of the edge, and the plastic nose sits in its own step.
   No screws or glue: the wall takes the pull of unplugging, and two posts on the lid sit behind the flange ears and take the push of plugging in. The socket rests on the lid.
   Recommended: a 1.1 A-hold resettable fuse (PTC) in the +5 V lead. It sits in the 9 × 14 × 4 mm fuse pocket halfway up the trunk channel. The spring pins are live and exposed, and a steel fridge magnet dropped into an empty bay will bridge them.
4. **Fridge magnets:** put 22 × 6×3 magnets in the lid's pockets (0.4 mm skin on the fridge side): four down each side, six behind the bays and eight in the centre band. They poke 0.4 mm up into Ø7.0 × 0.7 recesses in the plate.
   Fill the side columns first. The other fourteen are for grip: leave some empty only if the dock holds on your door without them.
5. **Lid inserts:** melt 4 M3 heat-set inserts (5.7 mm long, Ruthex/CNC Kitchen style) into the lid's corner bosses. The bosses are Ø8 × 4.6 mm and the holes Ø4.0 × 7.0 deep, leaving a 0.6 mm skin on the fridge side.
   Each insert sits flush with its boss top. For a different insert, change `insert_hole_d` / `insert_depth`.
   Press on a flat, heat-proof surface so the 0.6 mm skin stays flat, and keep the insert square. The boss wall is 2.0 mm.
6. **Close up:** set the plate on the lid. The bosses drop into Ø8.8 recesses in the plate's back (0.4 mm clearance all round, to allow for bulge and elephant foot). The screws locate the two parts.
7. **Face screws:** fit 4 × M3 × 14 countersunk screws (ISO 10642 / DIN 7991; black or stainless Torx looks most TE) from the front. They sit in Ø6.6 × 90° countersinks, 6 mm in from each edge (`scr_in`).
   Each screw takes the full length of its insert. The tip ends 0.9 mm below the insert and 0.4 mm above the skin.
   The hole is 1.3 mm deeper than the insert, which is room for the plastic the insert pushes down, but the screw tip reaches into that space.
   Test one corner first. If a screw goes tight with the plate still loose, use M3 × 12 (3.6 mm of thread in the insert) or file 1.5 mm off the tip. Do not force it: it will push through the fridge-side skin.

8. **Non-slip pads:** cut three strips of 1.1 mm self-adhesive silicone sheet (two 9 × 100 mm, one 14 × 100 mm; cut them 0.5 mm under size) and stick them in the recesses on the lid's fridge side.
   The recesses are 0.85 mm deep (`pad_t - pad_proud`), so the pads stand 0.25 mm proud and the silicone carries the dock, not the plastic.
   For a different sheet, set `pad_t` to its thickness without the backing paper. Keep `pad_proud` small: it adds to the magnet gap.

## Holding force (estimates, not measured)

Assumptions: a 6×3 N35–N42 disc pulls about 1 kg on thick steel; a puck weighs about 45 g (not weighed); each spring pin pushes 60–100 g.

- **Pucks:** two magnet pairs across a 1.2 mm gap (0.6 mm skin each side) pull roughly 0.3 kg each, 0.6 kg together. Two spring pins push back 0.1–0.2 kg, leaving about 0.4 kg (4 N) of clamp, plus the pogo's own ring magnets.
  The 3.0 mm pocket lip carries the weight. The 0.6 mm chamfers on the pocket rim and on the cover edge leave 1.8 mm of it working.
  A door swung open against its stop at 10 g pulls about 4.4 N on a puck, which is the whole margin.
  **Stack two magnets in each dock hole** (16 instead of 8; the holes are 8.4 mm deep) to gain roughly 40%.
- **Dock:** printed parts about 130–210 g depending on infill, plus four pucks, magnets and wiring: about 350–400 g.
  With the pads fitted the magnets work across 0.65 mm (0.4 mm skin plus 0.25 mm of pad), roughly 0.25 kg each on a thin door skin: 5.5 kg (54 N) for all 22.
  Silicone on painted steel grips at about 0.6–0.9, against 0.2–0.3 for bare PLA. That holds 32–49 N against 3.4–3.9 N of weight, a margin of 8× or more, and it stays above 6× while a puck is being pulled off.
  Without pads, 22 magnets on bare plastic give roughly 3–5×; the eight side magnets alone give 1.2–2×. Peel is not the problem (over 10× margin about the bottom edge).
  Test on the real door with four pucks.
- **Upside-down puck:** the magnets and the connector sit 12.1 mm above centre, so a puck docked upside down has no magnet hold and the spring pins push it out of the pocket. It will fall.

## Unverified

- **Lid inserts and M3 × 14 screws:** whether a screw bottoms on displaced plastic. Test one corner.
- **USB-C socket fit:** modelled from caliper measurements of one socket (flange 18.93 × 5.12 × 2.93, nose 10.61 × 5.12 × 1.4, shell 9.0 × 3.08 reaching 3.35 past the flange, rear body 10.57 × 5.05 × 5.25). Clearances are 0.2–0.3 mm, so test-print the top edge before the whole plate. Features: `UsbPocket`, `UsbNosePocket`, `UsbShellSlot*`, `UsbPost*`.
- **USB-C CC resistors:** assumed absent, not measured. The dock is specified for a USB-A to C cable.
- **Spring-pin pogo half:** body length 3.99 mm is measured. Flange Ø13.5 and 3 mm tails still come from the drawing; the tails end 1.2 mm above the lid. Check one before gluing.
- **Spring-pin travel:** the puck's back sits on the pocket floor, so the pins must compress fully flush. If they bottom out first, the puck rocks on them. Check with one pair.
- **Magnet pull, puck weight, door friction:** every number under "Holding force".
- **Cell size:** see the cover's caliper table. The model has 1.0 mm above the cell and 0.2 mm between its pocket and the lower +X screw post.
- **Reverse polarity and live contacts:** nothing in the model stops the offset spring pin touching a puck's centre contact while the puck is slid in off-centre by one ring radius, and the puck's contacts are tied to the board's VBUS, so they are live at 5 V whenever a USB cable is plugged into the puck.
  A series Schottky diode (SS14 or similar) in each puck's +5 V lead covers both. Not yet tried.
- **Charging temperature:** the 2-wire cell has no thermistor, so the charger has no temperature cut-off. Keep the dock away from door areas that run warm, and do not charge below 0 °C.
- **Pad thickness:** 1.1 mm is 1.22 mm measured with the backing paper, less an assumed 0.1 mm for the paper. Measure a peeled offcut.
