# Plan: kitchen timer pucks

Status: Phases 0–4 coded, built and simulator-tested; everything waiting for hardware test (2026-11-27).

## Decisions so far

| Topic | Decision | Why |
|-------|----------|-----|
| Board | V2 (CO5300 + CST820). Keep the BSP's runtime touch probe | docs/hardware.md "Board revision" |
| Wake | **No bodge wire.** Poll the TCA9554 over I2C from light sleep. Long idle off the dock → AXP2101 power-off | Expander INT isn't routed. See "Power model" |
| Battery | 200 mAh, **charge at 100 mA** (0.5C), 4.2 V termination, battery-temp sensing off (no NTC on board) | User confirmed cell capacity |
| Clock | Wi-Fi + SNTP while docked. POSIX TZ string in NVS (DST automatic). PCF85063 keeps time across resets and power-off | User choice |
| Max timer | 24 h. Under 1 h shows `M:SS`, 1 h and over shows `H:MM`, minutes rounded up (no seconds ring: dropped with the Big Type design) | User choice |
| Toolchain | ESP-IDF **v5.5.x**, LVGL **9.x** (same pinned version in firmware and simulator), C11. C++ only inside the AXP2101 adapter (XPowersLib) | Waveshare examples and BSP target IDF 5.5 |
| Board support | Use `waveshare/esp32_s3_touch_amoled_1_8` BSP for I2C, display and touch init. Our own HAL sits on top | Proven init sequence and the CST820 X-gap quirk come for free |
| Orientation | 0° / 180° from the IMU for the MVP (portrait, 368×448). 90°/270° is a stretch goal | Non-square panel: landscape needs a second layout |
| Per-puck config | One firmware image. Per-puck NVS partition (id, accent colour, chime, Wi-Fi, TZ) generated and flashed by `tools/provision.py` | No per-puck builds. Secrets stay out of git |
| Sounds | Synthesized at runtime (bell/FM tones), no audio files. Per-puck note pattern. Escalate volume and tempo | Small, easy to tune |
| BSP | Vendored v2.0.3 with a small patch exposing panel/touch handles | Needed for real panel sleep (SLPIN). firmware/components/VENDORED.md |
| IMU / RTC drivers | Own minimal register drivers, not SensorLib or the Waveshare components | Only a few registers needed. The libraries' interrupt features can't be used here (INT on the expander) |
| PMIC driver | XPowersLib, Waveshare's copy | Charge setup is safety-critical; use the tested library |
| PWR long-press | Firmware: 1.5 s = cancel/dismiss. AXP2101: 10 s = hardware power-off, kept as an emergency off | State is in NVS, so a hard off loses nothing |
| PWR tap reliability | Poll EXIO4 at 20 Hz. The AXP2101's own short-press IRQ fills in taps shorter than a poll | No interrupt line available |
| Motion | Software detection from polled accelerometer samples (QMI8658 low-power 21 Hz). Gyro off | IMU INT1 is on the expander |
| UI | Direction B "Big Type" (picked from 3 mockups). docs/ui.md | User choice, 2026-11-27 |
| Ready screen | Shows the last time; PWR starts it. That is "repeat last" | One press for the most common case |
| Light sleep | esp_pm auto light sleep + tickless idle. Blocked while docked, interacting or syncing. BSP patched to switch idle I2S off | docs/power.md |
| Time sync | Wi-Fi + SNTP only while docked, every 6 h; clock step applied on the UI thread together with the timers' end-time shift | No false alarms or jumps from a correction |
| Provisioning | tools/provision.py writes only the `puck` NVS partition from tools/pucks.csv (gitignored) | Re-provisioning keeps timer state and firmware |
| Auto-rotation | 180° by mirroring panel + touch, opt-in (`auto_rotate`) until verified | Axis sign and panel offset unknown without hardware |
| Chimes | Bell synth in core (shared by device and simulator), four pentatonic patterns differing in contour and rhythm | Recognisable by ear; you can listen before the board arrives |
| Settings | On-device screen (BOOT long press); saved in NVS, overriding provisioning | Changeable without a laptop |
| Alarm sync | ESP-NOW broadcast on channel 1; only docked pucks listen; radio shared with SNTP via radio.c | The receive radio is too expensive on battery |
| Fonts | Barlow Condensed (OFL) → LVGL bitmaps, 4 bpp, uncompressed. Digits only at the big sizes | LVGL can't read compressed fonts without an extra config switch; flash is plentiful |

## Power model (no bodge)

The expander INT pin is not routed, so the PWR button, PMIC IRQ and IMU interrupt reach the
ESP32 only over I2C. Touch INT (GPIO21) and BOOT (GPIO0) are direct GPIOs.

| State | Screen | CPU | Input polling | Exit |
|-------|--------|-----|---------------|------|
| Running / alarming | on, dark UI, dims 30 s after the last touch, pixel shift | awake at 40 MHz (240 MHz while interacting or alarming) | expander 20 Hz, IMU 10 Hz | never powers off; an alarm left alone gives up after 1 h |
| Paused | as running, off after 10 min | light sleep once the screen is off | 20 Hz, 10 Hz when idle | touch / PWR; off the dock the puck goes off at 45 min and comes back paused |
| Idle, docked | dim idle face, off after 5 min | awake (power is free, radio listens) | 10 Hz | lift off dock → set screen |
| Idle, undocked, recent | on → dim 30 s → off 2 min | awake while the screen is on, then light sleep | 10 Hz, IMU motion → wake | pickup / PWR (touch may not wake a dark screen) |
| Idle, undocked, > 45 min | — | **AXP2101 off** (µA) | none | PWR press, or dock (VBUS power-on: **verify**) |

Budget check: dark AMOLED ~15–30 mA + ESP32 awake at 40 MHz ~15–25 mA gives roughly
30–55 mA, so 3.5–6.5 h from 200 mAh. The 3 h target fits, to be measured in Phase 3.
docs/power.md has the full table and the reason there is no light sleep while the screen
is on.

The AXP2101 long-press power-off will be lengthened or disabled where the register allows.
Firmware handles PWR long-press itself (**verify** in Phase 0).

## Timekeeping

- The timer stores **absolute end time** (UTC epoch, from system time), never a countdown.
- Paused timers store remaining seconds.
- State is written to NVS on every state change (start, pause, resume, +time, alarm,
  dismiss) and once a minute while running, to keep the "clock lost" fallback fresh. Off
  the dock the battery log adds one write every 5 min. A 24 h run is about 1,500 small
  writes: decades of wear on the 24 KB NVS partition.
- Boot: system time comes from the PCF85063, then the NVS state is restored. If the end
  time has passed, the puck goes straight to **alarming** and shows "done 3 min ago".
- SNTP corrects the RTC when docked. The wall clock is the timers' only clock, so the step
  is applied on the UI thread together with a shift of every stored time (end time, alarm
  start, timeouts): remaining time does not change, only "ready at" does.

## Repo layout

```
kitchen-timer-pucks/
├── README.md              build/flash steps + running "test on hardware" checklist
├── docs/
│   ├── hardware.md        cited pin map
│   ├── plan.md            this file
│   ├── ui.md              chosen UI direction, screens, screen policy
│   └── power.md           power states, time sync, provisioning, battery measurement
├── core/                  pure C, no ESP-IDF or LVGL: timer state machine, time math,
│                          duration formatting, settings model
├── hal/include/hal.h      HAL interface: buttons, touch lock, clock, battery/VBUS,
│                          orientation, motion, audio, brightness, persist, sleep hints
├── ui/                    LVGL 9 screens + theme. Depends on core + hal.h only
├── firmware/
│   ├── app/               main ESP-IDF project (app_main, glue)
│   ├── bringup/           Phase 0 ESP-IDF project: one test screen per peripheral
│   └── components/
│       ├── board/         HAL implementation: expander poller, pmic, imu, rtc, audio, power
│       ├── esp32_s3_touch_amoled_1_8/  Waveshare BSP, vendored + small patch
│       └── XPowersLib/    vendored copy (AXP2101), see VENDORED.md
├── sim/                   SDL2 desktop simulator + fake HAL (keys for PWR/BOOT/dock/
│                          flip, time acceleration)
├── tests/                 host unit tests for core (CMake, own minimal harness)
└── tools/                 provision.py (NVS per puck), font generation, battery log
```

## Phases and dates

| Dates | Phase | Output |
|-------|-------|--------|
| Nov 27–30 | 0 bring-up + 1 core | `bringup` app with test screens; core state machine + host tests; repo + README |
| Nov 30–Dec 2 | 2a UI directions | 2–3 mockups for you to pick from |
| Dec 2–8 | 2b UI | built in simulator, then ported to device |
| Dec 8–13 | 3 power | sleep/wake, docking, power-off, battery measurement guide |
| **Dec 15** | **MVP** | set → run → alarm → dismiss on all four pucks |
| Dec 16–22 | 4 polish | per-puck chimes, flip gesture, ESP-NOW alarm sync, settings |
| Dec 23–24 | freeze | final flash + provisioning of all four |

## Your setup (needed before Phase 0 testing)

- ESP-IDF v5.5.x (Espressif's EIM installer, or `git clone -b v5.5.x` + `install.sh esp32s3`)
- `brew install cmake ninja` (simulator and host tests). SDL2 is already installed.
- Per puck: read the label on the back (V1/V2) and the capacity printed on the cell.
