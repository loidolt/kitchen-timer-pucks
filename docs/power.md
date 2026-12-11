# Power, docking and timekeeping (Phase 3)

## Power states

| State | Screen | CPU | Polling | Leaves it |
|-------|--------|-----|---------|-----------|
| On the dock | per [screen policy](ui.md#screen-policy-appc) | awake, no light sleep (power is free; USB console works); radio on to hear other pucks (setting HEAR OTHER PUCKS) | buttons 20 Hz / 10 Hz idle | lifting it |
| Interacting / alarm | on | awake, 240 MHz | 20 Hz | 30 s without touch or press; an alarm left alone gives up after 1 h |
| Timer running, nobody touching | on, 70 % | awake at 40 MHz (no light sleep while the screen is on, see below) | 20 Hz | timer ends, touch, press |
| Paused, nobody touching | 70 %, off at 10 min | as running; light sleep once the screen is off | 20 Hz, 10 Hz idle | touch, PWR, pickup; off the dock the puck switches off at 45 min |
| Idle off the dock | 100 %, 35 % at 30 s, off at 2 min | awake at 40 MHz while the screen is on, then **light sleep**, controller at 4 Hz | 10 Hz, IMU 4 Hz | pickup (motion), PWR, docking; touch may not wake it |
| Off (AXP2101) | off | off; only the PMIC and RTC run | none | PWR press; docking (**verify**) |

Goes fully off: idle or paused off the dock for 45 min, or idle or paused off the dock with
the battery below 3350 mV for 5 s (the screen then says EMPTY: PUT ON DOCK for 3 s first). A running or alarming timer is never powered off. A paused one
is saved and comes back paused. While running on a low battery the header says LOW BATTERY
instead of "ready".

Light-sleep locks (`firmware/app/main/hal_esp32.c`, `pm_update()`): no light sleep while
docked, while interacting, during a time sync, or **while the screen is on**. Max CPU clock
only while interacting. Drivers hold their own locks during SPI/I2C transfers. The I2S
channels are switched off between chimes (vendored BSP patch).

Why not while the screen is on: touch arrives as an edge interrupt on GPIO21, which a
sleeping chip does not see, and waking on the pin replaces that interrupt with a level one
and comes too late for the pulse anyway. Keeping the CPU awake (at 40 MHz) costs a few mA
next to the display and keeps touch reliable. With the screen off, PWR and picking the puck
up wake it; a touch may not.

LVGL's tick comes from `esp_timer_get_time()` (`board_display_start()`), not from the LVGL
port's 5 ms periodic timer, which would wake the chip 200 times a second.

## Timekeeping

- The RTC (PCF85063) holds UTC and keeps running while the puck is off, powered from the
  battery through the AXP2101. Boot loads it into the system clock.
- Docked with Wi-Fi provisioned: 5 s after boot, then every 6 h, the puck joins Wi-Fi, asks
  `pool.ntp.org`, updates the RTC and releases its Wi-Fi lease. Docked peer listening keeps the radio on. On failure it
  retries every 10 min while docked. Lifting the puck mid-sync abandons it.
- The clock step is applied on the UI thread, in the same tick that shifts the timers'
  stored end times in milliseconds. Firmware holds the RTC stopped until the rebased timer is
  committed and the new calendar reads back correctly. After an interrupted update, a stopped
  RTC restores a running timer paused at its last saved remainder. A completed update restores
  the running deadline. A failed RTC write schedules another sync.
- The time zone (POSIX TZ string, DST included) comes from provisioning. Until a puck
  has synced or its RTC was set, "ready at" stays hidden.

## Provisioning a puck

```bash
cp tools/pucks.example.csv tools/pucks.csv
```

Fill in Wi-Fi and time zone (`tools/pucks.csv` is gitignored). Examples: `CET-1CEST,M3.5.0,M10.5.0/3`
(Central Europe), `GMT0BST,M3.5.0/1,M10.5.0` (UK), `EST5EDT,M3.2.0,M11.1.0` (US Eastern),
`PST8PDT,M3.2.0,M11.1.0` (US Pacific), `MST7MDT,M3.2.0,M11.1.0` (US Mountain).

To keep Wi-Fi details out of the file, any cell can instead be an
[OpenBao](https://openbao.org) reference, `bao:<path>#<field>`, which `provision.py` reads with
`bao kv get` when it runs. For example, store them once:

```bash
bao kv put lra/pucks wifi_ssid='MyNetwork' wifi_pass=-
```

(`-` makes `bao` read the password from standard input, so it stays out of your shell
history.) Then set the Wi-Fi columns to `bao:lra/pucks#wifi_ssid` and
`bao:lra/pucks#wifi_pass`. Log in to OpenBao and set `BAO_ADDR` before provisioning.

With the puck on USB:

```bash
. ~/esp/esp-idf/export.sh && python tools/provision.py --puck 1 --port /dev/cu.usbmodem1101
```

This writes only the `puck` partition: firmware and timer state stay. Reset the puck to
apply. The Wi-Fi password is stored unencrypted on the puck, and in the image file if you
pass `--out`.

## Budget (estimates, to be replaced by measurements)

| Part | Running, screen 70 % | Idle, screen off |
|------|----------------------|------------------|
| AMOLED, mostly black, digits + tide | 15–30 mA | ~0 (panel asleep) |
| ESP32-S3: awake at 40 MHz (running), light sleep (screen off) | 15–25 mA | 1–3 mA |
| IMU (low-power accel), touch, PMIC, RTC | ~1 mA | ~1 mA |
| **Total** | **~30–55 mA** | **~2–4 mA** |

200 mAh at 30–55 mA is 3.5–6.5 h of running, so the 3 h target still fits, with less margin
than before. Idle and screen off, about 2–4 days before the 45-minute power-off kicks in
anyway.

## Measuring battery life

### A. Battery log (no tools needed)

The firmware logs battery voltage and gauge percentage every 5 minutes while off the
dock, and prints the last session when docked.

1. Charge on the dock until the dock face shows `full`.
2. Lift it, set **3h00** (three quick flicks up, then fine-tune slowly) and start it. Put it down somewhere and don't touch it.
3. When the alarm has rung, or the next morning (the puck may have switched itself off;
   pressing PWR is fine, the log carries on), put the puck back on the
   dock with USB connected to your computer, then run `idf.py -p PORT monitor` and save the
   output (or open the monitor first and then dock it).
4. Run the parser on the saved output:

```bash
python3 tools/batlog.py monitor.txt --csv battery.csv
```

Note the summary lines. Run 2 is the same with the puck idle (no timer), to check the
dim → off → power-off sequence.

### B. Current (optional, needs a multimeter)

Put a multimeter (mA range) in series with the battery lead, e.g. on an MX1.25 extension
cable with one wire opened. With USB **unplugged**, note the current:

1. Ready screen, full brightness
2. Running, after 30 s untouched (70 %)
3. Idle, 35 % (after 30 s)
4. Idle, screen off (after 2 min)
5. Fully off (AXP2101), using the bring-up app's "Hold to power off"

## To verify on hardware

- Light sleep actually happens when undocked with the screen off (B.4 should be far below
  B.1; B.2 only drops by the brightness). If B.4 stays above ~10 mA, something holds a PM
  lock or keeps waking the chip: dump the PM locks (`esp_pm_dump_locks()`) to find it.
- Sound still works after the I2S power patch (Snd page, and the alarm).
- Docking a powered-off puck turns it on. If not, only PWR wakes it from "off". That's
  acceptable, but the dock face then never appears after a power-off.
- The first SNTP sync logs `synced; clock moved ... ms; RTC updated`.
- Auto-rotation (`auto_rotate=1` in pucks.csv): turning the puck upside down flips the
  screen, and touches still land under the finger. The axis is measured (upright reads
  y = +1 g in screen axes, see [hardware reference](hardware.md#register-references)); the
  CST820 panel offset when flipped is still an assumption until checked.
