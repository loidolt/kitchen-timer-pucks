# Kitchen timer pucks

Open-source firmware for small, single-purpose kitchen timers ("pucks"): pick one up, set
a time, start it, put it next to the pot. Each puck is one timer. Up to four pucks share
one firmware image and tell each other when an alarm goes off.

<div class="shots" markdown>
<figure markdown>
![Ready screen: 5:00, QUICK SET, START](img/sim/ready.png)
<figcaption>Ready</figcaption>
</figure>
<figure markdown>
![Running timer, screen locked](img/sim/running_locked.png)
<figcaption>Running</figcaption>
</figure>
<figure markdown>
![Paused timer](img/sim/paused.png)
<figcaption>Paused</figcaption>
</figure>
<figure markdown>
![Alarm screen with DISMISS](img/sim/alarm.png)
<figcaption>Alarm</figcaption>
</figure>
</div>

Screens rendered by the [simulator](simulator.md) from the current code.

Hardware: [Waveshare ESP32-S3-Touch-AMOLED-1.8](https://www.waveshare.com/esp32-s3-touch-amoled-1.8.htm)
(V2 board: CO5300 panel, CST820 touch) with a 200 mAh LiPo, sitting on a magnetic USB-C
charging dock.

## Features

- Big, glove- and flour-friendly UI: swipe-drum time picker, big QUICK SET presets, one-button start
- Absolute end-time timers that survive resets, brownouts and power-off (RTC + NVS)
- Escalating synthesized bell chimes, a different pattern per puck
- Alarm sync between pucks over ESP-NOW
- Wi-Fi + SNTP time sync while docked, with automatic DST via POSIX TZ strings
- Light sleep and auto power-off for a few hours of runtime on a 200 mAh cell
- SDL desktop simulator and host unit tests, so most of it runs without a board

## Where to go

| I want to | Page |
|-----------|------|
| Try it without a board | [Simulator](simulator.md) |
| Build, flash and provision pucks | [Getting started](getting-started.md) |
| Check a new board, step by step | [Hardware test checklist](hardware-test.md), after [Safety](safety.md) |
| Look up a pin or an I2C address | [Hardware reference](hardware.md) |
| Know what each screen and button does | [UI](ui.md) |
| Understand power states, time sync, battery life | [Power and time](power.md) |
| See why it is built this way | [Design decisions](plan.md) |

## Status

| Phase | State |
|-------|-------|
| 0 Bring-up | Firmware builds. **Waiting for hardware test** ([checklist](hardware-test.md)) |
| 1 Timer core | Done: state machine, time math, persistence, button gestures. 32 host tests pass |
| 2 UI | Direction B "Big Type" built and passing the simulator smoke test. Ported: `firmware/app` builds. **Waiting for hardware test** |
| 3 Power | Light sleep, SNTP while docked, provisioning, low-battery off, battery log, opt-in rotation. Builds; simulator-tested. **Waiting for hardware test** |
| 4 Polish | Bell chimes per puck, settings screen, alarm sync over ESP-NOW, flip dwell. Builds; simulator-tested. **Waiting for hardware test** |

## Contributing

Issues and pull requests are welcome on
[GitHub](https://github.com/loidolt/kitchen-timer-pucks). Hardware test results, good or
bad, are useful too: open an issue with the checklist item, the boot log and what you saw.
