# Simulator

No board needed. Install the host tools first: [Setup](getting-started.md#setup).

Runs the real timer core, app controller and LVGL screen on your computer. The hardware is
faked behind `hal.h`: keyboard for buttons, a virtual clock you can speed up, file-based
"flash", and speaker output through SDL.

```bash
cmake -S sim -B build/sim -G Ninja && cmake --build build/sim
```

```bash
./build/sim/puck_sim --puck 1
```

## Keys

| Key | Does |
|-----|------|
| Mouse | finger |
| Space / L | PWR short / long |
| B / N | BOOT short (+1 min, or repeat last) / long |
| D | dock / undock |
| M / F / R | motion / flip face-down / rotate 180° when enabled in Settings |
| J | clock correction +60 s (SNTP) |
| P | puck 2's alarm on / off (received on the dock when peer listening is enabled) |
| N on the ready screen | settings |
| X | reset (brownout): restores from saved state |
| `]` `[` `0` | time 4x faster / slower / real time |

The window title shows state, speed, dock, battery and screen brightness. `--puck 2..4`
switches the accent colour and chime. `--fresh` clears the saved timer and settings in
the chosen state directory. The X key simulates a reset that preserves both records.

## Headless mode

Headless mode runs scripts and saves screenshots (used for UI checks and mockups):

```bash
./build/sim/puck_sim --headless --fresh --script sim/scripts/smoke.txt
```

The test suite includes the smoke script and reset, storage-failure and clock-correction regressions.

```bash
ctest --test-dir build/sim
```

In scripts, `wait` renders intervening frames. `advance` runs the same LVGL timers and input
cadence while skipping intermediate pixel drawing. `queue` and `stall` let the recovery test
place a press before expiry and deliver it after the deadline.

The screenshots on this site are made this way, by `tools/docs_shots.sh`.

Headless `key battery_unknown` hides the percentage while retaining measured voltage.
`key battery_ok` restores a known reading. `key clock_unset` and `key clock_set` change
RTC validity. Reset while a run has an unset clock to exercise the saved-time pause.
`expect_label ADD TIME` checks for an exact label in the active screen's visible object
tree, useful when the picker and the underlying countdown share the same timer state.

## Fonts

After changing sizes or glyphs in `tools/gen_fonts.sh`, run it (needs Node and Python 3) and rebuild.
It also makes the digits equal-width and takes them out of the kerning, in every font
(`tools/font_tabular.py`), so numbers don't shift as they change.

## Not simulated

The hardware itself (display driver, PMIC, IO expander, IMU). [Phase 0 bring-up](hardware-test.md#phase-0-bring-up-app-firmwarebringup)
needs the real board.
