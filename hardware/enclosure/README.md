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
- **Pogo wiring:** two short wires go from the pogo tails to the factory header along the board's +Y edge. Centre (+5 V) runs through an SS14 Schottky diode to the **VBUS** pad, and the ring goes to the **GND** pad next to it. Pad mapping, soldering notes and meter checks are in [docs/hardware.md](../../docs/hardware.md#power).
  The two pads sit in the -X corner of the header at about (-9, 18) (estimated from a photo; check with calipers), about 10 mm from the pogo centre and 3–4 mm outside its flange.
  Run the wires above the left magnet boss at (-11.5, 11), or around it. There is about 7 mm between the PCB back and the cover floor there, so there is room for the diode in heatshrink. Keep it clear of `PRT0002 (2)`.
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
The front face has no screws: 13 socket-head screws go in from the fridge side, where the door hides them. The plate is grey and the 3 mm lid is a white band. Each bay is marked only by its laser-engraved number.
Labels and spec text are laser-marked (`fridge-dock-laser.svg`), not printed.

## Room to grab a puck

- **Between columns:** an 18 mm gap (`gap_x`), so one finger fits beside each puck. The outer sides open past the plate edge.
- **Between rows:** a 10 mm gap (`gap_y`).
- **Grip:** each puck stands 13.2 mm proud of the face, which is enough to pinch it by its sides.

Every bay position follows `pw`, `ph`, `gap_x`, `gap_y` and the margins (`m_side`, `m_bot`, `m_top`). The plate size `W`/`H` is computed from them.
`fridge-dock.sc` also has four `Proxy_Puck` stand-ins (full puck size) for checking clearance. They are not in the exports. They are 16.6 mm tall, the board-model figure; the real puck is 0.4 mm shorter.

| File | Use |
|------|-----|
| `fridge-dock-front.3mf` | the grey front plate. Print it face up |
| `fridge-dock-lid.3mf` | the white 3 mm back lid. Print it with the fridge side down |
| `fridge-dock.step` | all dock parts |
| `fridge-dock.sc` | SolidCraft source. It also contains two imported puck covers, used for the fit check |
| `fridge-dock-laser.svg` | 1:1 laser artwork for the front face. Black is engrave, red is a guide only |
| `tools/laser_svg.py` | rebuilds the SVG: `uv run --with fonttools python tools/laser_svg.py ../../assets/fonts/BarlowCondensed-SemiBold.ttf fridge-dock-laser.svg` |

## Printing

`fridge-dock.gcode.3mf` is sliced and ready: both parts on one plate for the X1 Carbon (0.4 nozzle, Bambu PLA Matte, Nardo Gray `#757575`, textured PEI, 0.12 mm High Quality, 2 walls, 15% gyroid). It takes about 5 h 21 min and 93 g.
**Supports are off**, on purpose: every ceiling on the underside is a bridge, so there is nothing to pick out.
The 30 places where a hole goes up through a ring-shaped ceiling (13 insert holes and the 4 pogo seats in the plate, 13 screw holes in the lid) would otherwise need support or print as loops in mid-air. Each has two 0.24 mm sacrificial-bridge steps (`bridge_step`): the first layer is cut as a slot across the hole, the next as a square.
That way every layer spans edge to edge, and the round hole stays clear inside both shapes, so nothing needs drilling. Leave supports off if you re-slice; Bambu's tree(auto) still marks these as overhangs.

To re-slice after a CAD change, export the two parts again (`fridge-dock-front.3mf`, `fridge-dock-lid.3mf`) and run, from the repo root:

```bash
python3 tools/slice.py hardware/enclosure/fridge-dock-front.3mf hardware/enclosure/fridge-dock-lid.3mf --place FrontPlate=69.6,128 --place BackLid=186.4,128 --set enable_support=0 --reference hardware/enclosure/puck-back-cover.gcode.3mf --out hardware/enclosure/fridge-dock.gcode.3mf
```

It slices with the Bambu Studio app's own slicer and the same X1 Carbon system presets the app uses.
It refuses to write a file whose start, end or layer-change G-code isn't the X1 Carbon's own.
`--reference` takes any `.gcode.3mf` sliced in the Bambu Studio app for the X1 Carbon. The tool checks that every printer setting matches that file.
See `python3 tools/slice.py --help` for the filament, process and bed options.

- **Front plate:** print it face up. The puck pockets are on top. The eight puck-magnet pockets open into the pocket floors. Everything else (pogo recesses, wire channels, USB-C pocket, screw-boss recesses, insert holes) opens from the bed side, so no supports are needed. The widest bridge is the 13.3 mm ceiling of the USB-C pocket.
- **Lid:** print it fridge side down (white gives a two-tone look against the grey plate; the sliced file uses Nardo Gray for both). The 13 screw bosses and the two small USB posts point up. The fridge side is flat apart from the 13 screw counterbores. It prints straight on the bed, so it is the smoothest face on the part and the pads stick to it directly.
  A smooth PEI or glass plate gives a better pad surface than textured PEI. Wipe the face with isopropyl alcohol before sticking the pads.

## Laser marking (xTool P3)

`fridge-dock-laser.svg` holds the bay numbers 01–04 (Barlow Condensed, the puck UI font), `USB-C 5V ⎓` over the cable exit, `TD-4 TIMER DOCK` along the bottom, and hairline ticks at each puck's centre height.
The text is already converted to outlines, so no font needs to be installed.

1. In XCS, set the red layer (plate outline, pockets) to **ignore / no output**. Use it only to line up on the camera view. Engrave the black layer.
2. Lay the printed plate face up and align the red outline to it.
3. PLA marks with low contrast. Run a small power/speed test grid on a scrap print first.
   For crisp dark marks: cover the face with masking tape, engrave through the tape, wipe dark paint into the marks, then peel the tape.

## Assembly

1. **Pogo, spring-pin half:** press one into each bay from the back. The flange sits against the step in the Ø14 recess, 4.0 mm below the pocket floor (`pogo_seat`; the body measures 3.99 mm flange to face), so the body face ends flush with the floor. Glue it with epoxy.
   The seat's first layer is cut as a 12.2 mm slot (`PogoBridgeSlot*`) so it prints as straight spans. The flange therefore bears on two strips either side of the slot, not a full ring. Keep the epoxy on those strips and the flange rim.
   The two halves differ: the puck half is 4.21 mm and has its own `pogo_seat` in the cover file.
2. **Puck magnets (6×3):** drop them into the 8 pockets in the pocket floors, beside each pogo, and glue them (CA or epoxy).
   The pockets are Ø6.2 × 3.1 (`mag_pocket`), so a 3.0 mm magnet sits 0.1 mm below the floor and the puck never rubs on it.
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
5. **Plate inserts:** melt 13 M3 heat-set inserts (5.7 mm long, Ruthex/CNC Kitchen style) into the holes in the plate's back. Each hole is Ø4.0 × 6.0 (`insert_hole_d`, `insert_depth`) and starts at the ceiling of a Ø9.4 boss recess.
   The first 1.5 mm is a Ø4.2 lead-in (`insert_lead_d`, `insert_lead_h`), so the insert's 3.97 mm leading end drops in and stands square before you press.
   The insert sits flush with the recess ceiling and the hole ends 1.2 mm below the front face, so press slowly and stop at flush: pushing further will bulge the front.
   Pressing raises a rim of plastic around each mouth. Leave it: the lid has room for it (next step).
   All 13 sit in the margins and gaps, never under a pocket.
6. **Close up:** set the plate on the lid. The lid's 13 Ø8.6 × 4.0 bosses drop into the Ø9.4 recesses (0.4 mm clearance all round), which locates the two parts.
   Each boss stops 0.8 mm short of the recess ceiling (`swell_gap`) and has a Ø6.0 × 0.5 relief in its top (`swell_relief_d`, `swell_relief_h`), so the insert's rim has 1.3 mm of room and can't hold the parts apart.
   The plate and lid clamp face to face; the bosses never touch the plate. If the faces still don't close, the rim is over 1.3 mm: trim it flush with a knife.
7. **Back screws:** fit 13 × **M3 × 8** socket-head screws (ISO 4762) from the fridge side, before the pads.
   Each head sits in a Ø5.9 × 3.3 counterbore (`cb_d`, `cb_depth`), 0.3 mm below the fridge face, and clamps 3.2 mm of boss.
   An 8 mm screw takes 3.4 mm of thread in the insert and stops 2.6 mm short of the hole's end. Don't use 10 or 12: a 10 bottoms in the hole and a 12 pushes through the front face.
   Layout: the four corners and the middle of each side (6 mm in), two between the middle magnets at x ±20.1, two each along the top and bottom edges at x ±28.2, and one at the bottom centre. None sits under a pad strip, a magnet or the USB pocket.


8. **Non-slip pads:** cut three strips of self-adhesive silicone sheet, two 9 × 100 mm and one 14 × 100 mm, and stick them flat on the lid's fridge face.
   The 14 mm strip goes down the centre. The 9 mm strips are centred 38.7 mm either side of it, so their outer edges sit 11.2 mm in from the side edges. All three stop 12 mm short of the top and bottom edges.
   In those places they clear every screw head and every magnet by at least 1.5 mm. Keep them off the counterbores.
   The pads hold the whole face off the door, so their thickness adds straight to the magnet gap. The thinnest sheet that still grips is best (see "Holding force").

## Holding force (estimates, not measured)

Assumptions: a 6×3 N35–N42 disc pulls about 1 kg on thick steel; a puck weighs about 45 g (not weighed); each spring pin pushes 60–100 g.

- **Pucks:** two magnet pairs across a 0.7 mm gap (the cover's 0.6 mm skin plus the 0.1 mm the dock magnets sit below the floor) pull roughly 0.45 kg each, 0.9 kg together. Two spring pins push back 0.1–0.2 kg, leaving about 0.7 kg (7 N) of clamp, plus the pogo's own ring magnets.
  The 3.0 mm pocket lip carries the weight. The 0.6 mm chamfers on the pocket rim and on the cover edge leave 1.8 mm of it working.
  A door swung open against its stop at 10 g pulls about 4.4 N on a puck, about 1.6× margin. If pucks come off too easily or too hard, the gap is set by `mag_pocket`.
- **Dock:** printed parts about 130–210 g depending on infill, plus four pucks, magnets and wiring: about 350–400 g.
  With 1.1 mm pads stuck on the flat face the magnets work across 1.5 mm (0.4 mm skin plus the pad), roughly 0.13 kg each on a thin door skin: 2.9 kg (28 N) for all 22.
  Silicone on painted steel grips at about 0.6–0.9, against 0.2–0.3 for bare PLA. That holds 17–25 N against 3.4–3.9 N of weight, a margin of about 4–7×.
  A 0.5 mm sheet shrinks the gap to 0.9 mm, roughly 0.2 kg per magnet, and lifts the margin to about 7–10×. Use one if you can get it.
  Without pads, 22 magnets on bare plastic give roughly 3–5×; the eight side magnets alone give 1.2–2×. Peel is not the problem (over 10× margin about the bottom edge).
  Test on the real door with four pucks.
- **Upside-down puck:** the magnets and the connector sit 12.1 mm above centre, so a puck docked upside down has no magnet hold and the spring pins push it out of the pocket. It will fall.

## Unverified

- **Plate inserts:** whether pressing an insert 1.2 mm under the front face marks the face. Test one in a scrap corner first.
- **USB-C socket fit:** modelled from caliper measurements of one socket (flange 18.93 × 5.12 × 2.93, nose 10.61 × 5.12 × 1.4, shell 9.0 × 3.08 reaching 3.35 past the flange, rear body 10.57 × 5.05 × 5.25). Clearances are 0.2–0.3 mm, so test-print the top edge before the whole plate. Features: `UsbPocket`, `UsbNosePocket`, `UsbShellSlot*`, `UsbPost*`.
- **USB-C CC resistors:** assumed absent, not measured. The dock is specified for a USB-A to C cable.
- **Spring-pin pogo half:** body length 3.99 mm is measured. Flange Ø13.5 and 3 mm tails still come from the drawing; the tails end 1.2 mm above the lid. Check one before gluing.
- **Spring-pin travel:** the puck's back sits on the pocket floor, so the pins must compress fully flush. If they bottom out first, the puck rocks on them. Check with one pair.
- **Magnet pull, puck weight, door friction:** every number under "Holding force".
- **Cell size:** see the cover's caliper table. The model has 1.0 mm above the cell and 0.2 mm between its pocket and the lower +X screw post.
- **Reverse polarity and live contacts:** nothing in the model stops the offset spring pin touching a puck's centre contact while the puck is slid in off-centre by one ring radius, and the puck's contacts are tied to the board's VBUS, so they are live at 5 V whenever a USB cable is plugged into the puck.
  A series Schottky diode (SS14 or similar) in each puck's +5 V lead covers both. It is now part of the puck wiring (see "Pogo wiring" above), but not yet tried on a unit.
- **Charging temperature:** the 2-wire cell has no thermistor, so the charger has no temperature cut-off. Keep the dock away from door areas that run warm, and do not charge below 0 °C.
- **Pad thickness:** 1.1 mm is 1.22 mm measured with the backing paper, less an assumed 0.1 mm for the paper. The holding-force numbers assume 1.1 mm.
