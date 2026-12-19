# Kitchen timer pucks

[![Tests](https://github.com/loidolt/kitchen-timer-pucks/actions/workflows/tests.yml/badge.svg)](https://github.com/loidolt/kitchen-timer-pucks/actions/workflows/tests.yml)
[![Docs](https://github.com/loidolt/kitchen-timer-pucks/actions/workflows/docs.yml/badge.svg)](https://loidolt.github.io/kitchen-timer-pucks/)

Open-source firmware for small, single-purpose kitchen timers ("pucks"): pick one up, set
a time, start it, put it next to the pot. Each puck is one timer. Up to four pucks share
one firmware image and tell each other when an alarm goes off.

**Documentation: <https://loidolt.github.io/kitchen-timer-pucks/>**

<img src="https://loidolt.github.io/kitchen-timer-pucks/img/sim/ready.png" width="150" alt="Ready screen"> <img src="https://loidolt.github.io/kitchen-timer-pucks/img/sim/running_locked.png" width="150" alt="Running timer"> <img src="https://loidolt.github.io/kitchen-timer-pucks/img/sim/alarm.png" width="150" alt="Alarm">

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

## Documentation

The docs site is built from [`docs/`](docs/) with MkDocs:

- [Getting started](https://loidolt.github.io/kitchen-timer-pucks/getting-started/): setup, host tests, build, flash, provision
- [Simulator](https://loidolt.github.io/kitchen-timer-pucks/simulator/): run the real UI on your computer, keys, headless scripts
- [Hardware reference](https://loidolt.github.io/kitchen-timer-pucks/hardware/): pin map, with a source for every pin
- [Hardware test checklist](https://loidolt.github.io/kitchen-timer-pucks/hardware-test/): what to check on a real board, phase by phase
- [Safety](https://loidolt.github.io/kitchen-timer-pucks/safety/): battery and charging
- [Design decisions](https://loidolt.github.io/kitchen-timer-pucks/plan/), [UI](https://loidolt.github.io/kitchen-timer-pucks/ui/), [Power and time](https://loidolt.github.io/kitchen-timer-pucks/power/)

## Status

Phases 0–4 (bring-up, timer core, UI, power, polish) are coded, built and simulator-tested;
**hardware testing is pending**. Details: [status table](https://loidolt.github.io/kitchen-timer-pucks/#status).

## Quick start (no board needed)

On macOS (Linux: `cmake`, `ninja` and `libsdl2-dev` from your package manager):

```bash
brew install cmake ninja sdl2
```

```bash
cmake -S sim -B build/sim -G Ninja && cmake --build build/sim
```

```bash
./build/sim/puck_sim --puck 1
```

Keys, firmware builds and flashing: see the docs.

## Layout

```
core/       timer state machine + time math (pure C, no ESP-IDF)   -> host tests
hal/        hal.h: what the UI needs from a device (firmware and simulator implement it)
ui/         app controller + Big Type screen, shared by firmware and simulator
sim/        SDL desktop simulator, fake HAL, headless script runner
firmware/   app/ (the timer), bringup/ (one test page per peripheral), components/
tests/      host unit tests
tools/      fonts, provisioning, battery log, docs screenshots, slicing (slice.py)
docs/       the docs site (mkdocs.yml)
```

## Contributing

Issues and pull requests are welcome. Before sending a change, run the host tests and the
simulator smoke test:

```bash
cmake -S tests -B build/tests -G Ninja && cmake --build build/tests && ./build/tests/test_core
```

```bash
ctest --test-dir build/sim
```

Hardware test results, good or bad, are useful too: open an issue with the checklist item,
the boot log and what you saw.

To preview the docs site, render the screenshots (needs the simulator's build tools), then
serve it at <http://127.0.0.1:8000> (needs [uv](https://docs.astral.sh/uv/); or
`pip install -r requirements-docs.txt` and run `mkdocs serve`):

```bash
tools/docs_shots.sh
```

```bash
uvx --python 3.13 --with-requirements requirements-docs.txt mkdocs serve
```

## Safety

This project charges a LiPo cell. The charge settings are written for a 200 mAh cell; if
yours differs, change them in `firmware/components/board/board_pmic.cpp` before flashing.
Read [Safety](https://loidolt.github.io/kitchen-timer-pucks/safety/) before plugging a battery in, and don't leave charging cells
unattended until you have checked the Phase 0 power items of the
[hardware test checklist](https://loidolt.github.io/kitchen-timer-pucks/hardware-test/). The software comes with no warranty (see LICENSE).

## License

MIT, see [LICENSE](LICENSE). Vendored components keep their own licenses: the Waveshare
BSP (Apache-2.0), XPowersLib (MIT) and the Barlow Condensed fonts (SIL OFL 1.1). Details in
[firmware/components/VENDORED.md](firmware/components/VENDORED.md).
