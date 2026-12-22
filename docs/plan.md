# Design: kitchen timer pucks

Status: Phases 0–4 coded, built and simulator-tested; awaiting hardware testing (see the
[test checklist](hardware-test.md)).

## Decisions so far

| Topic | Decision | Why |
|-------|----------|-----|
| Board | V2 (CO5300 + CST820). Keep the BSP's runtime touch probe | [Hardware reference, "Board revision"](hardware.md#board-revision) |
| Wake | **No bodge wire.** Poll the TCA9554 over I2C from light sleep. Long idle off the dock → AXP2101 power-off | Expander INT isn't routed. See "Power model" |
| Battery | 200 mAh, **charge at 100 mA** (0.5C), 4.2 V termination, battery-temp sensing off (no NTC on board) | 0.5C is a conservative rate for a small LiPo with no temperature sensing |
| Clock | Wi-Fi + SNTP while docked. POSIX TZ string in NVS (DST automatic). PCF85063 keeps time across resets and power-off | No manual clock setting on the device |
| Max timer | 24 h. Under 1 h shows `M:SS`, 1 h and over shows `HhMM`, minutes rounded up (no seconds ring: dropped with the Big Type design) | Covers any kitchen task; seconds matter only under 1 h |
| Toolchain | ESP-IDF **v5.5.x**, LVGL **9.x** (same pinned version in firmware and simulator), C11. C++ only inside the AXP2101 adapter (XPowersLib) | Waveshare examples and BSP target IDF 5.5 |
| Board support | Use `waveshare/esp32_s3_touch_amoled_1_8` BSP for I2C, display and touch init. Our own HAL sits on top | Uses the V2 panel sequence and CST820 X-gap from the BSP |
| Orientation | 0° / 180° from the IMU (portrait, 368×448). 90°/270° is a stretch goal | Non-square panel: landscape needs a second layout |
| Per-puck config | One firmware image. Per-puck NVS partition (id, accent colour, chime, Wi-Fi, TZ) generated and flashed by `tools/provision.py` | No per-puck builds. Secrets stay out of git |
| Sounds | Synthesized at runtime (bell/FM tones), no audio files. Per-puck note pattern. Escalate volume and tempo | Small, easy to tune |
| BSP | Vendored v2.0.3 with a small patch exposing panel/touch handles | Needed for real panel sleep (SLPIN). [VENDORED.md](https://github.com/loidolt/kitchen-timer-pucks/blob/main/firmware/components/VENDORED.md) |
| IMU / RTC drivers | Own minimal register drivers, not SensorLib or the Waveshare components | Only a few registers needed. The libraries' interrupt features can't be used here (INT on the expander) |
| PMIC driver | XPowersLib, Waveshare's copy | Charge setup is safety-critical; use the tested library |
| PWR long-press | Firmware: 1.5 s = cancel/dismiss. AXP2101: 10 s = hardware power-off, kept as an emergency off | The firmware processes the cancel before the hardware cuts power |
| PWR tap reliability | Poll EXIO4 at 20 Hz. The AXP2101's own short-press IRQ fills in taps shorter than a poll | No interrupt line available |
| Motion | Software detection from polled accelerometer samples (QMI8658 low-power 21 Hz). Gyro off | IMU INT1 is on the expander |
| UI | Direction B "Big Type" (picked from 3 mockups). [UI](ui.md) | Readable at a distance, large touch targets |
| Ready screen | Shows the last time; PWR starts it. That is "repeat last" | One press for the most common case |
| Light sleep | esp_pm auto light sleep + tickless idle. Blocked while docked, interacting or syncing. BSP patched to switch idle I2S off | [Power and time](power.md) |
| Time sync | Wi-Fi + SNTP only while docked, every 6 h; clock step applied on the UI thread together with the timers' end-time shift | No false alarms or jumps from a correction |
| Provisioning | tools/provision.py writes only the `puck` NVS partition from tools/pucks.csv (gitignored) | Re-provisioning keeps timer state and firmware |
| Auto-rotation | 180° by mirroring panel + touch, opt-in (`auto_rotate`) until verified | Axis sign and panel offset unknown without hardware |
| Chimes | Bell synth in core (shared by device and simulator), four pentatonic patterns differing in contour and rhythm | Recognisable by ear; you can listen before the board arrives |
| Settings | On-device screen (BOOT long press); saved in NVS, overriding provisioning | Changeable without a laptop |
| Alarm sync | Removed. It was an ESP-NOW broadcast when an alarm started | Dropped to keep the radio off away from the dock. (The reboot loop at alarm start that prompted this turned out to be LVGL running out of its 64 KB pool, fixed by `CONFIG_LV_USE_CLIB_MALLOC`) |
| Fonts | Barlow Condensed (OFL) → LVGL bitmaps, 4 bpp, uncompressed. Digits only at the big sizes | LVGL can't read compressed fonts without an extra config switch; flash is plentiful |

## Power model (no bodge)

The expander INT pin is not routed, so the PWR button, PMIC IRQ and IMU interrupt reach the
ESP32 only over I2C. Touch INT (GPIO21) and BOOT (GPIO0) are direct GPIOs.

| State | Screen | CPU | Input polling | Exit |
|-------|--------|-----|---------------|------|
| Running / alarming | running dims after 30 s and shifts pixels. The alarm keeps the running level and holds position | awake at 40 MHz (240 MHz while interacting or alarming) | expander 20 Hz, IMU 10 Hz | never powers off; an alarm left alone gives up after 1 h |
| Paused | as running, off after 10 min | light sleep once the screen is off | 20 Hz, 10 Hz when idle | touch / PWR; off the dock the puck goes off at 45 min and comes back paused |
| Idle, docked | dim idle face, off after 5 min | awake (power is free) | 10 Hz | lift off dock → set screen |
| Idle, undocked, recent | on → dim 30 s → off 2 min | awake while the screen is on, then light sleep | 10 Hz, IMU motion → wake | pickup / PWR (touch may not wake a dark screen) |
| Idle, undocked, > 45 min | — | **AXP2101 off** (µA) | none | PWR press, or dock (VBUS power-on: **verify**) |

Budget check: dark AMOLED ~15–30 mA + ESP32 awake at 40 MHz ~15–25 mA gives roughly
30–55 mA, so 3.5–6.5 h from 200 mAh. The 3 h target fits, to be measured in Phase 3.
[Power and time](power.md#power-states) has the full table and the reason there is no light sleep while the screen
is on.

Firmware programs and reads back the 10 s hardware power-off. A running timer cancels at the firmware’s 1.5 s threshold earlier in the same hold. Verify both in Phase 0.

## Timekeeping

- The timer stores **absolute end time** (UTC epoch, from system time), never a countdown.
- Paused timers store remaining milliseconds.
- State is written to NVS on every state change (start, pause, resume, +time, alarm,
  dismiss) and once a minute while running, to keep the "clock lost" fallback fresh. Off
  the dock the battery log adds one write every 5 min. A 24 h run is about 1,500 small
  writes: decades of wear on the 24 KB NVS partition.
- Boot: system time comes from the PCF85063, then the NVS state is restored. If the end
  time has passed, the puck goes straight to **alarming** and shows the overdue duration with a minus sign. An alarm already overdue by an hour gives up on the next tick.
- During docked sync, the controller holds the RTC stopped, commits a snapshot with the corrected
  deadline, then writes and verifies the RTC calendar before releasing STOP. The UI shifts
  the deadline and reminders by the same millisecond correction. A reset while STOP is set
  restores the saved remainder paused.

## Repo layout

```
kitchen-timer-pucks/
├── README.md              short intro, links to the docs site
├── mkdocs.yml             docs site (this site), built from docs/
├── docs/
│   ├── index.md, getting-started.md, simulator.md
│   ├── hardware.md        cited pin map
│   ├── hardware-test.md   "test on hardware" checklist
│   ├── safety.md          battery and charging
│   ├── plan.md            this file (design decisions)
│   ├── ui.md              chosen UI direction, screens, screen policy
│   └── power.md           power states, time sync, provisioning, battery measurement
├── core/                  pure C, no ESP-IDF or LVGL: timer state machine, time math,
│                          duration formatting, synth and chimes
├── hal/include/hal.h      HAL interface: buttons, clock, battery/VBUS,
│                          orientation, motion, audio, brightness, persist, sleep hints
├── ui/                    controller, settings, touch lock and LVGL 9 screens
├── firmware/
│   ├── app/               main ESP-IDF project (app_main, glue)
│   ├── bringup/           Phase 0 ESP-IDF project: one test screen per peripheral
│   └── components/
│       ├── board/         device drivers: expander poller, PMIC, IMU, RTC, audio, power
│       ├── esp32_s3_touch_amoled_1_8/  Waveshare BSP, vendored + small patch
│       └── XPowersLib/    vendored copy (AXP2101), see VENDORED.md
├── sim/                   SDL2 desktop simulator + fake HAL (keys for PWR/BOOT/dock/
│                          flip, time acceleration)
├── tests/                 host tests for core and RTC/PMIC register access (CMake, own minimal harness)
└── tools/                 provision.py (NVS per puck), font generation, battery log,
                           docs_shots.sh (screenshots for this site)
```
