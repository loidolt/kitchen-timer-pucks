---
description: Full check and review of the puck back cover and the fridge dock (front plate + lid) in SolidCraft
argument-hint: "[part or concern to focus on, optional]"
---

Check and review the printed enclosure parts end to end: fit, printability, assembly, electrical safety, holding force, usability and look. Focus: $ARGUMENTS
(if empty, cover every part).

## The product

There are four kitchen-timer pucks: a Waveshare ESP32-S3-Touch-AMOLED-1.8 (V2) in its stock black case, with a new 3D-printed back cover.
A 2×2 dock is magnetised flat to the upper corner of a fridge door. Each puck sticks to the dock face on magnets and charges through a magnetic pogo connector. The dock is fed by one USB-C pigtail out of its top edge.
This is a gift with a deadline: MVP 2026-12-15, hard deadline 2026-12-24. Rank findings by what would make a part fail, be unsafe, or need a reprint. Polish comes last.

Read before changing anything:
- `hardware/enclosure/README.md`: every part, its parameters, the print and assembly steps, holding-force estimates and the open items.
- `docs/hardware.md` and `docs/safety.md`: board facts (pins, battery connector, charge current) and LiPo and charging safety.
- The user's purchased parts, with dimensions:
  - pogo connector pair from the drawing: flat half Ø12 × 5 body + Ø13.5 × 0.8 flange; spring half Ø12 × 4 body + flange, 3 mm tails
  - 6 × 3 mm disc magnets
  - 502025 LiPo (5 × 20 × 25, 200 mAh)
  - 2-wire USB-C female pigtail
  - M3 heat-set inserts (5.7 long, Ø4.0 hole)
  - M3 socket-head screws (ISO 4762) in 8, 10 and 12 mm; no countersunk screws

## Parts and files

| Part | Source | Print files |
|------|--------|-------------|
| Puck back cover | `hardware/enclosure/puck-back-cover.sc`. Uses Waveshare's coordinates: display front z = 0, PCB back z = -7.4. Contains the Waveshare board STEP for clearance checks | `puck-back-cover.3mf`, `.step` |
| Dock front plate | `hardware/enclosure/fridge-dock.sc` (plate centred on the origin, fridge face z = 0) | `fridge-dock-front.3mf` |
| Dock back lid | same `.sc` | `fridge-dock-lid.3mf` |
| Laser artwork | `hardware/enclosure/tools/laser_svg.py` → `fridge-dock-laser.svg` (1:1, black = engrave, red = guide) | |

The SolidCraft MCP can only open files from its own folders (`open` names them in its error). Copy the `.sc` and `.step` files there first.
Never `save` over the repo files unless you changed the design on purpose. Keep screenshots, sections and scratch scripts in the scratchpad.

## Design language (keep it consistent)

- **Overall look:** teenage-engineering-style flat slabs. Crisp R4 plan corners, a 0.6 mm chamfer on visible edges, and no ornamental cutouts (the finger scoops were rejected).
- **Screws:** none on the front face. 13 M3 × 8 socket-head screws go in from the fridge side, into heat-set inserts in the plate.
- **Colour:** a grey plate with a white 3 mm lid band. Bays are marked only by laser-engraved numbers; there are no colour dots.
- **Markings:** laser-engraved from the SVG, never as modeled text. Labels use Barlow Condensed (the puck UI font).
- **Look changes:** offer 2-4 options first (multi-select, recommended first). Fix clear bugs directly and say so.

## How to work

1. **Inventory.**
   - List every body, feature and user parameter in both designs: `inspect_design {"measure":false,"sketches":false,"timeline":"summary"}`.
   - Check that no feature has an error or warning.
   - Check that the 3MF and STEP files in the repo match the current `.sc`. Export to the scratchpad and compare the volumes with `measure`.
2. **Fit, measured, not eyeballed.**
   - **Puck back cover:** run `inspect.interference` against every Waveshare board body. Expect only the board model's own internal overlaps. The cover, the 502025 cell, the pogo flat half (with its tails), the magnets and the screw bosses should overlap nothing.
     Report the smallest gap to the tallest parts (MX1.25 connector, PRT0001 shield, SOT-23) with `measure` on two items.
     The speaker is not in the STEP. Say what it could hit in its PCB cutout (about X -14…-5, Y 1…10).
   - **Dock:** import `puck-back-cover.step` into each bay at the resting pose: a translation of (bay x, bay y - 0.4, 28.4) with no rotation, because the puck rests on the pocket's bottom edge.
     Check the cover against the front plate and the lid. Check that the pogo centres line up (dock and puck pogo at bay + (1, 12.1)) and that the magnet axes line up. Report the gap all round the puck in its pocket.
   - **Plate and lid:** check them against each other. The bosses sit in their recesses with clearance, and the fridge magnets sit in their recesses.
3. **Printability.** For each part, in its stated print orientation, take sections (`inspect.section`) through every feature that opens from the bed side.
   - Overhangs over 45° and bridge spans (the 12 mm USB-C pocket ceiling is the known widest).
   - Thinnest walls and skins: the magnet skins are 0.6 / 0.4 mm, insert boss walls, the wall between the plate edge and the screw recess, and the floor under each pogo.
   - Holes sized for FDM: insert Ø4.0, M3 clearance Ø3.4, magnet Ø6.2, pogo Ø12.2 / Ø13.8 / Ø14.
   - Elephant foot on bed-side faces that must fit (lid holes, bed-side recesses).
4. **Assembly, step by step from the README.** Can each step actually be done, in that order?
   - Is there room for the soldering iron to reach the pogo tails?
   - Can wires run in the channels to the USB-C pocket, and is there room for 24-26 AWG wire and solder joints?
   - Can heat-set inserts go in square to the boss? Is there tool access for gluing the magnets?
   - Does the screw length engage the insert without bottoming or breaking through the fridge-side skin?
   - What happens if a magnet goes in with the wrong pole?
5. **Electrical and safety.**
   - **Pogo polarity:** check pin mapping across all four bays and the pucks. The centre pin must be the same rail everywhere.
   - **Shorts:** can a docked or half-docked puck short +5 V to GND through the ring and offset pin? Nickel-plated magnets are conductive, so check that none can touch or bridge the contacts.
   - **Exposed 5 V:** spring pins are live on a fridge door. Check whether a fallen metal object, such as a fridge magnet or a knife, could bridge them.
   - **USB-C CC pull-downs:** without them, a USB-C charger supplies no power.
   - **LiPo:** check `docs/safety.md`. The cell needs no pressure on it and room to swell, nothing sharp near it, and charge heat inside a closed cover. Fridge doors can be cool or warm, so note the temperature range.
6. **Holding force and handling.** Redo the README estimates and flag anything that depends on numbers nobody has measured.
   - **Puck on the vertical face:** compare the magnet pull at the real gaps (0.6 mm dock skin + 0.6 mm cover skin) with the pogo spring push and the puck weight. Is the 2.5 mm pocket lip enough, given the cover's 0.8 mm edge fillet?
   - **Dock on the door:** with 4 pucks, compare shear (friction) and peel (puck weight about 31 mm off the door) against 8 fridge magnets. Check the door-swing shock too.
   - **Grabbing:** an 18 mm gap between columns and 10 mm between rows, with 13.4 mm of puck proud of the face. Can you remove and replace one puck one-handed without knocking a neighbour? Does it self-locate on the magnets?
   - **Wrong orientation:** what happens if a puck is docked upside down or rotated? The pogo sits 12.1 mm above centre, so it won't charge, and the magnets may still hold it. Say whether that is obvious to the user.
7. **Parameters.** Run `check_parameters` on the values most likely to change after measuring:
   - cover: `case_h`, `puck_t`, `scr_x`, `scr_y`, `boss_gap`
   - dock: `gap_x`, `gap_y`, `pocket_d`, `mag_pocket`, `cb_depth`, `boss_h`, `insert_hole_d`, `insert_depth`

   Expect `errors: []`. Check that holes, bosses and pockets move as they should (`body_topology {"faces":"cylinders"}`). Flag anything hard-coded that should follow a parameter: channels, fridge magnet positions, label positions, the USB-C pocket.
8. **Look.**
   - Take model screenshots at iso, top and bottom. Check them against the design language: edge treatment consistent across parts, label alignment, proportions of the margins.
   - Overlay the laser SVG guide on a top-view render, or compare coordinates. Check that it matches the model: pocket outlines and plate outline.
9. **Docs.** Check every number in `hardware/enclosure/README.md` against the models: dimensions, part list, screw length, insert size, magnet counts (8 in the pucks, 8 on the dock face, 22 for the fridge) and screw and insert counts (13 each).
   Update the README and the "Unverified" list for anything you change or find.
10. **Do not commit** until asked.

## Verify every change

- Before each stage, compute the expected volume and bounding box by hand. Compare with `measure` after it. A cut that leaves the volume unchanged has missed.
- Re-run the interference checks from step 2 after any geometry change.
- Re-export the 3MF and STEP files, regenerate the laser SVG if positions moved, and copy them into `hardware/enclosure/`.

## Report format

For each part (puck back cover, dock front plate, dock lid, laser artwork), list:
- each finding with its severity: **reprint** (part fails or won't assemble), **safety**, **risk** (depends on an unmeasured number), or **polish**
- the measurement, section or screenshot that shows it
- what you changed or propose, and what is left

End with:
- the caliper measurements the user should take before printing
- the parts to test-print first (for example, one dock bay and the cover's pogo boss)
- open questions
