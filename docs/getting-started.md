# Getting started

No board yet? Do [Setup](#setup) (host tools only), then run the [simulator](simulator.md).

## Setup

Instructions are for macOS; on Linux use your package manager for `cmake`, `ninja` and
`libsdl2-dev`, and `/dev/ttyACM*` for the serial port.

Host tools for the tests and the simulator:

```bash
brew install cmake ninja sdl2
```

ESP-IDF **v5.5.6** (installed at `~/esp/esp-idf`), only needed to build firmware:

```bash
mkdir -p ~/esp && cd ~/esp && git clone -b v5.5.6 --depth 1 --recursive --shallow-submodules https://github.com/espressif/esp-idf.git
```

```bash
~/esp/esp-idf/install.sh esp32s3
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

## Build and flash

!!! warning "New board? Bring-up first"
    Read [Safety](safety.md), then flash the bring-up app and work through
    [Phase 0 of the test checklist](hardware-test.md#phase-0-bring-up-app-firmwarebringup)
    before flashing the timer firmware. It checks the charger settings, among other things.

Build the timer firmware:

```bash
cd firmware/app && idf.py build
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

`sdkconfig` is generated from `firmware/sdkconfig.common` and is not in git. After pulling a
change to the defaults, delete it so it is rebuilt (same for `firmware/bringup`):

```bash
rm -f firmware/app/sdkconfig firmware/bringup/sdkconfig
```

## Provision each puck

Until a puck is provisioned it runs as puck 1 (orange), time zone UTC, no Wi-Fi time sync.
Provision each puck (number, colour, chime, Wi-Fi, time zone): see
[Provisioning a puck](power.md#provisioning-a-puck).

## Update over Wi-Fi

After the first USB flash, later firmware goes over Wi-Fi. Each puck has two app slots: an
update writes the one not running, then the puck restarts into it.

1. Build: `cd firmware/app && idf.py build`. The file is `firmware/app/build/puck.bin`.
2. On the puck: long-press BOOT for Settings, scroll to **FIRMWARE UPDATE**. It joins the
   provisioned Wi-Fi and shows an address and a 4-digit code. The puck must be on the ready
   screen (no timer running).
3. On a phone or laptop on the same Wi-Fi, open the address, pick `puck.bin`, type the code,
   **Upload**. The puck shows the progress, then restarts (about 3 s).

Or from the terminal (use the address and code on the screen):

```bash
curl --data-binary @firmware/app/build/puck.bin -H 'X-Code: 1234' http://192.168.1.42/update
```

The puck accepts only an ESP32-S3 image of this project (not the bring-up app) and checks its
checksum before switching. Three wrong codes in a row and it shows a new one. The page closes
after 10 min untouched, or with BACK or any button.

The new firmware boots on trial. If it doesn't run for 20 s (it crashes or gets reset), the
bootloader goes back to the previous firmware on the next boot. That includes a reset you do
yourself in those 20 s.

A USB flash always writes slot 0 and resets the choice, so `idf.py flash` still works as
before. The settings, timer state and provisioning stay through either kind of update.

!!! note "Security"
    The page is plain HTTP and only runs while FIRMWARE UPDATE is open on the puck. The code
    is the only check: anyone on your Wi-Fi who can see the screen could upload firmware.
    Images are not signed.

## Next

- [Hardware test checklist](hardware-test.md): what to check on a real board, phase by phase
- [UI](ui.md): every screen and what touch and the buttons do on it
