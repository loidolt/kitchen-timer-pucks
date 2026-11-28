# Kitchen timer pucks

[![Tests](https://github.com/loidolt/kitchen-timer-pucks/actions/workflows/tests.yml/badge.svg)](https://github.com/loidolt/kitchen-timer-pucks/actions/workflows/tests.yml)

Open-source firmware for small, single-purpose kitchen timers ("pucks"): pick one up, set
a time, start it, put it next to the pot. Each puck is one timer. Up to four pucks share
one firmware image and tell each other when an alarm goes off.

Hardware: [Waveshare ESP32-S3-Touch-AMOLED-1.8](https://www.waveshare.com/esp32-s3-touch-amoled-1.8.htm)
(V2 board: CO5300 panel, CST820 touch) with a 200 mAh LiPo, sitting on a magnetic USB-C
charging dock.

Features:

- Big, glove- and flour-friendly UI: swipe-drum time picker, preset chips, one-button start
- Absolute end-time timers that survive resets, brownouts and power-off (RTC + NVS)
- Escalating synthesized bell chimes, a different pattern per puck
- Alarm sync between pucks over ESP-NOW
- Wi-Fi + SNTP time sync while docked, with automatic DST via POSIX TZ strings
- Light sleep and auto power-off for a few hours of runtime on a 200 mAh cell
- SDL desktop simulator and host unit tests, so most of it runs without a board

- [docs/plan.md](docs/plan.md): design decisions, power model, timekeeping
- [docs/hardware.md](docs/hardware.md): pin map, with a source for every pin
- [docs/ui.md](docs/ui.md): the chosen UI ("Big Type"), screens, screen policy
- [docs/power.md](docs/power.md): power states, time sync, provisioning, measuring battery life

## Status

| Phase | State |
|-------|-------|
| 0 Bring-up | Firmware builds. **Waiting for hardware test** (checklist below) |
| 1 Timer core | Done: state machine, time math, persistence, button gestures. 32 host tests pass |
| 2 UI | Direction B "Big Type" built and passing the simulator smoke test. Ported: `firmware/app` builds. **Waiting for hardware test** |
| 3 Power | Light sleep, SNTP while docked, provisioning, low-battery off, battery log, opt-in rotation. Builds; simulator-tested. **Waiting for hardware test** |
| 4 Polish | Bell chimes per puck, settings screen, alarm sync over ESP-NOW, flip dwell. Builds; simulator-tested. **Waiting for hardware test** |

## Layout

```
core/       timer state machine + time math (pure C, no ESP-IDF)   -> host tests
hal/        hal.h: what the UI needs from a device (firmware and simulator implement it)
ui/         app controller (inputs -> timer core -> sound/persist/screen policy) + Big Type screen. Shared
  fonts/    generated LVGL fonts (tools/gen_fonts.sh, from assets/fonts)
sim/        SDL desktop simulator, fake HAL, headless script runner
firmware/
  app/      the timer firmware (hal_esp32.c implements hal.h)
  bringup/  Phase 0 test app: one page per peripheral
  components/
    board/  IO expander, PMIC, IMU, RTC, audio, button polling
    esp32_s3_touch_amoled_1_8/   Waveshare BSP v2.0.3, vendored + small patch
    XPowersLib/                  AXP2101 driver, vendored (see VENDORED.md)
  partitions.csv, sdkconfig.common
tests/      host unit tests
tools/      gen_fonts.sh (+ font_tabular.py), provision.py (per-puck identity), batlog.py (battery runtime)
assets/     source fonts (Barlow Condensed, OFL)
docs/
```

## Setup

Instructions are for macOS; on Linux use your package manager for `cmake`, `ninja` and
`libsdl2-dev`, and `/dev/ttyACM*` for the serial port.

ESP-IDF **v5.5.6** (installed at `~/esp/esp-idf`):

```bash
mkdir -p ~/esp && cd ~/esp && git clone -b v5.5.6 --depth 1 --recursive --shallow-submodules https://github.com/espressif/esp-idf.git
```

```bash
~/esp/esp-idf/install.sh esp32s3
```

Host tools for the tests and the simulator:

```bash
brew install cmake ninja sdl2
```

Every new terminal that builds firmware needs:

```bash
. ~/esp/esp-idf/export.sh
```

## Host tests

```bash
cmake -S tests -B build/tests -G Ninja && cmake --build build/tests && ./build/tests/test_core
```

Runs with AddressSanitizer and UBSan. Expected last line: `414 checks, 0 failures`.

## Simulator (no board needed)

Runs the real timer core, app controller and LVGL screen on your computer. The hardware is
faked behind `hal.h`: keyboard for buttons, a virtual clock you can speed up, file-based
"flash", and speaker output through SDL.

```bash
cmake -S sim -B build/sim -G Ninja && cmake --build build/sim
```

```bash
./build/sim/puck_sim --puck 1
```

| Key | Does |
|-----|------|
| Mouse | finger |
| Space / L | PWR short / long |
| B / N | BOOT short (+1 min, or repeat last) / long |
| D | dock / undock |
| M / F / R | motion / flip face-down / rotate 180° |
| J | clock correction +60 s (SNTP) |
| P | puck 2's alarm on / off (alarm sync) |
| N on the ready screen | settings |
| X | reset (brownout): restores from saved state |
| `]` `[` `0` | time 4x faster / slower / real time |

The window title shows state, speed, dock, battery and screen brightness. `--puck 2..4`
switches the accent colour and chime. `--fresh` clears saved state.

Headless mode runs scripts and saves screenshots (used for UI checks and mockups):

```bash
./build/sim/puck_sim --headless --fresh --script sim/scripts/smoke.txt
```

```bash
ctest --test-dir build/sim
```

Fonts: after changing sizes or glyphs in `tools/gen_fonts.sh`, run it (needs Node and Python 3) and rebuild.
It also makes the digits equal-width (`tools/font_tabular.py`).

Not simulated: the hardware itself (display driver, PMIC, IO expander, IMU). Phase 0
bring-up needs the real board.

## Timer firmware: build and flash

```bash
cd firmware/app && idf.py build
```

`sdkconfig` is generated from `firmware/sdkconfig.common` and is not in git. After pulling a
change to the defaults, delete it so it is rebuilt (same for `firmware/bringup`):

```bash
rm -f firmware/app/sdkconfig firmware/bringup/sdkconfig
```

```bash
idf.py -p /dev/cu.usbmodem1101 flash monitor
```

Until a puck is provisioned it runs as puck 1 (amber), time zone UTC, no Wi-Fi time sync.
Provision each puck (number, colour, chime, Wi-Fi, time zone): see
[docs/power.md](docs/power.md#provisioning-a-puck).

## Bring-up firmware: build and flash

```bash
cd firmware/bringup && idf.py build
```

Connect the puck by USB-C, then find the port:

```bash
ls /dev/cu.usbmodem*
```

```bash
idf.py -p /dev/cu.usbmodem1101 flash monitor
```

Use your port name. Quit the monitor with `Ctrl+]`.

If flashing can't connect: hold **BOOT**, plug in USB (or tap PWR to power on), release
BOOT, flash again. After flashing in download mode, tap PWR or replug USB to run.

## Safety notes

- Charge current is **100 mA** (0.5C for the 200 mAh cell). The firmware writes the charge
  registers itself and reads each one back at every boot; if one does not stick it switches
  charging off and logs `CHARGER NOT CONFIGURED` (the bring-up Info page then shows the PMIC
  as failed). The Power page shows the value read back from the PMIC. It must say
  `100 mA, 4200 mV` in white. If it is red, unplug the battery and do not charge it.
- XPowersLib's own charge setters are not used: the vendored copy's
  `setChargerTerminationCurr()` overwrites the charge current (firmware/components/VENDORED.md).
- **Never flash Waveshare's `90_axp2101_pmu` example onto a puck.** It sets 400 mA (2C).
- Holding PWR for 10 s is a hardware power-off (AXP2101), kept as an emergency off.

## Test on hardware

Tick items as you go. For anything that fails, keep the boot log (the first ~40 lines
from `idf.py monitor`) and a note or photo of what you saw; attach them if you open an issue.

### Before flashing (once per puck)

- [ ] Label on the back says **V2** (CO5300 + CST820). If it says V1, stop: the pin map and drivers here are for V2.
- [ ] Capacity printed on the cell is 200 mAh.
- [ ] Battery connector polarity matches the board marking (red to +) before plugging it in.

### Phase 0: bring-up app (`firmware/bringup`)

Navigation: tap the tab names at the top, or long-press BOOT for the next page.

**Info**
- [ ] Every init item says `OK`.
- [ ] I2C list shows exactly: `0x15` CST820, `0x18` ES8311, `0x20` TCA9554, `0x34` AXP2101,
      `0x51` PCF85063, `0x6B` QMI8658. Note any address that is missing or marked unknown.
      (This settles the three addresses marked VERIFY in docs/hardware.md.)

**LCD**
- [ ] Bars read red, green, blue, white, black from left to right.
- [ ] A thin white frame is visible on **all four** screen edges. A missing edge means the
      panel offset is wrong.
- [ ] The brightness slider dims smoothly. At 0 the screen is black.
- [ ] "Sleep panel 3 s": the screen goes black, then comes back with the same content.

**Touch**
- [ ] Dots appear right under your finger, including near all four edges and corners.
- [ ] The "seen" range reaches about x 0..367 and y 0..447. Note if it is offset or mirrored.
- [ ] Try a wet finger and a floury finger. Note phantom touches or missed touches.

**Keys**
- [ ] Quick PWR tap: `PWR short` plus a click sound. 10 quick taps give exactly 10.
- [ ] Hold PWR 2 s: one `PWR long`, and no `PWR short` after it.
- [ ] `PMIC key short` also counts taps (diagnostic only). Note if it misses any.
- [ ] BOOT short and long are counted. BOOT long changes page.
- [ ] Hold PWR about 12 s: the puck powers off at about 10 s. Then tap PWR: does it turn on?
      Note how long you had to press.

**Pwr**
- [ ] `Set:` reads `100 mA, 4200 mV` in white.
- [ ] Off the dock: `VBUS out`, battery between 3500 and 4200 mV, percentage plausible.
- [ ] On the dock: `VBUS in` appears in the log within about 1 s, charger says charging
      (const current), VBUS about 5000 mV. Lift it: `VBUS out`.
- [ ] After 15 min of charging, the cell is not warm to the touch.
- [ ] Note the time from about 3.7 V to `done`. Expect about 2–2.5 h.
- [ ] "Hold to power off" (long press): the screen goes dark. Then try **(a)** tapping PWR
      and **(b)**, after powering off again, placing it on the dock. Note which turns it back
      on. This decides how the "fully off" state wakes up.

**Snd**
- [ ] The three beeps are clearly different volumes. Is 100 % loud enough across the kitchen
      over a range hood? Any rattle or distortion?
- [ ] "Chime" plays three notes. "Stop" cuts it off.

**IMU**
- [ ] Flat, screen up: z ≈ +1.00. Screen down: z ≈ −1.00. `|a|` ≈ 1.00 whenever still.
- [ ] Hold it the way it sits on the dock and note the orientation text and which axis
      reads about ±1. Do the same upside down. (Needed to map auto-rotation.)
- [ ] Picking it up or tapping the table shows `MOTION`. Resting shows `still`.

**RTC**
- [ ] A new board probably says `LOST / never set`. Press Set: it changes to `VALID` and ticks.
- [ ] Power off from the Pwr page, wait 1 min, power on: still `VALID`, about 1 min later.
- [ ] After 1 h running, `RTC vs CPU` is within ±1 s.

### Phase 1: timer core

No hardware needed. Covered by the host tests.

### Phase 2: timer app (`firmware/app`), after Phase 0 passes

- [ ] Boots to the ready screen: amber `1`, `5:00`, chips, START. Text crisp, nothing cut off
      at the edges.
- [ ] Swipe the digits up: the time grows one step per ~1 cm, with a faint click. Swipe down:
      it shrinks. Does the direction feel natural?
- [ ] Chip `10` then START: runs, with two rising notes. Taps do nothing at once (the hint
      lights up); swipe up from the bottom edge unlocks (PAUSE, +1 MIN, +5 MIN appear).
- [ ] PWR: pause / resume / (on ready) start. Hold PWR 1.5 s: cancels.
- [ ] Mid-run, hold PWR for 10 s (hardware power-off), wait 30 s, tap PWR: the timer comes
      back running with the right time left (needs the RTC set: Phase 0 RTC page), and the
      press that switched it on does not pause or cancel it.
- [ ] Unplug the battery mid-run, reconnect after 30 s: the timer comes back **paused** with
      about the time it had (the RTC loses power with the battery, so the clock is unknown).
- [ ] Switch the puck on from "off" with a long-ish PWR press (hold until the screen lights):
      it shows the ready screen and does not start a timer.
- [ ] 20 quick PWR taps on the ready screen after leaving it alone for a minute: every tap
      counts (start / pause / resume ...).
- [ ] Let it run out: the screen turns amber and blinks; chimes get louder over 90 s.
      +5 MIN snoozes, DISMISS or PWR stops it. Is the first, gentle chime audible from
      across the kitchen? After DISMISS no further chime plays.
- [ ] Leave an alarm alone: after 1 h it gives up, the screen goes dark and, off the dock,
      the puck switches itself off. Switched on again (or picked up before that), the ready
      screen says "rang at" with the right time, until the next start or a PWR long press.
- [ ] Pause a timer and leave it: two falling notes, then a soft double note every minute;
      screen off after 10 min; PWR wakes it, still paused.
- [ ] Wet fingers on the locked running screen: no changes.
- [ ] Leave it idle off the dock: dims at 30 s, off at 2 min. The first PWR press only wakes
      it. Picking it up wakes it too. Note whether a touch wakes it (it may not).
- [ ] After 40 s untouched on the running screen, the unlock swipe still works first time.
- [ ] On the dock: dim face with the number (in the puck's colour) and charge after 10 s.
- [ ] Note any lag in the drum or the countdown.

**How it feels to use** (from the UX review, docs/ui.md)

- [ ] Dock face at 12 %: is the number readable from 2 m in daylight, and not a glow in a
      dark kitchen at night? Note a better level if not.
- [ ] Running screen (70 %) under the brightest light in the kitchen, from 3 m and from 45°
      to the side: can you read the time?
- [ ] The tide tint: visible at all at 70 %? If the panel crushes it to black, say so.
- [ ] Set 1 h on the drum: it reads `1h00`, and `59:00` shows `1h00` as the next value.
- [ ] Watch a timer count through 9:20, 9:19 ... 9:10: the digits stay in place.
- [ ] With wet fingers, tap each chip five times and START five times. Count wrong chips,
      missed taps and taps that register twice (a double tap on START must not add time).
- [ ] With wet fingers, set 7:00 and 1:30 with the drum. Note overshoot and whether a single
      step is easy to land.
- [ ] Leave a few drops of water on a locked running screen for a minute: it stays locked.
- [ ] Pick a running puck up by its sides ten times without looking. Count how often PWR or
      BOOT gets pressed. When it pauses, do you hear it?
- [ ] Start, pause, resume and cancel cues, and the paused reminder: audible at arm's
      length, not annoying? Try ALARM VOLUME at SOFT and LOUD.
- [ ] Alarm, first 20 s, with the extractor fan on, from the next room: heard or not?
      Repeat at SOFT and LOUD.
- [ ] Two pucks alarming together: can you tell which chime is which with your eyes closed?
- [ ] Alarm blink from 3 m: noticeable in the corner of the eye? Unpleasant up close?
- [ ] As the alarm appears, tap where DISMISS is straight away: nothing for the first
      moment, then it dismisses. Does the delay feel like a missed tap?
- [ ] The four colours side by side on the real panel. If you can, ask someone who is
      red-green colour blind to tell pucks 2 and 3 apart.
- [ ] Screen off, press PWR once: how long until the screen is on? Does it feel like a
      swallowed press?
- [ ] Another puck's alarm while this one runs or is paused: the banner replaces the top
      line and the time stays fully visible.
- [ ] With ROTATE SCREEN on, upside down: every touch lands under the finger, and the
      unlock swipe starts from the edge nearest you.

### Phase 3: power and time (`firmware/app`), after Phase 2 passes

- [ ] Provision each puck (`tools/provision.py`). After a reset, each shows its own number
      and colour.
- [ ] On the dock with Wi-Fi provisioned: within about 15 s the monitor logs
      `synced; clock moved ... ms; RTC updated`, and "ready at" shows the right local time.
- [ ] Start a timer, dock it, wait for a sync: the time left does not jump.
- [ ] Sound still works (chimes, drum clicks) after the I2S power patch.
- [ ] Battery log run A from [docs/power.md](docs/power.md): a 3 h timer off the dock. Keep
      the `tools/batlog.py` summary.
- [ ] Optional current measurements B.1–B.5 from docs/power.md.
- [ ] Idle off the dock for 45 min: the puck switches itself off. PWR turns it back on.
      Does putting it on the dock also turn it on?
- [ ] Optional: `auto_rotate=1`, re-provision, turn the puck upside down: the screen flips and
      touches land under the finger. Note anything that is offset.

### Phase 4: polish (`firmware/app`)

- [ ] Each puck plays its own chime (Rise, Ding-dong, Cascade, Knock-knock). Can you tell
      them apart from the next room? Is the speaker loud and clean enough at LOUD?
- [ ] BOOT long press on the ready screen opens settings. Each row toggles; ALARM VOLUME plays
      a preview. Settings stay after unplugging.
- [ ] FLIP TO PAUSE on: put a running puck face down for a second: it pauses. Face down while
      it alarms: it dismisses. A quick tumble does nothing.
- [ ] Alarm sync: two pucks, one on the dock. Let the other one's alarm go off (on the dock
      or off it): the docked one chimes softly every 8 s and shows "PUCK n IS DONE" in that
      puck's colour. Dismissing stops it within a few seconds.
- [ ] With HEAR OTHER PUCKS off, nothing happens on the docked puck.

## Contributing

Issues and pull requests are welcome. Before sending a change, run the host tests and the
simulator smoke test (`ctest --test-dir build/sim`). Hardware test results, good or bad, are
useful too: open an issue with the checklist item, the boot log and what you saw.

## Safety

This project charges a LiPo cell. The charge settings are written for a 200 mAh cell; if
yours differs, change them in `firmware/components/board/board_pmic.cpp` before flashing.
Don't leave charging cells unattended until you have checked the Phase 0 power items above.
The software comes with no warranty (see LICENSE).

## License

MIT, see [LICENSE](LICENSE). Vendored components keep their own licenses: the Waveshare
BSP (Apache-2.0), XPowersLib (MIT) and the Barlow Condensed fonts (SIL OFL 1.1). Details in
[firmware/components/VENDORED.md](firmware/components/VENDORED.md).
