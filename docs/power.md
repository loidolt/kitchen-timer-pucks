# Power, docking and timekeeping (Phase 3)

## Power states

| State | Screen | CPU | Polling | Leaves it |
|-------|--------|-----|---------|-----------|
| On the dock | per screen policy (docs/ui.md) | awake, no light sleep (power is free; USB console works); radio on to hear other pucks (setting OTHER PUCKS) | buttons 20 Hz / 10 Hz idle | lifting it |
| Interacting / alarm | on | awake, 240 MHz | 20 Hz | 30 s without touch or press |
| Timer running, nobody touching | on, 70 % | **light sleep** between 1 Hz redraws, 40–240 MHz | 20 Hz | timer ends, touch, press |
| Idle off the dock | 100 %, 35 % at 30 s, off at 2 min | light sleep, controller at 4 Hz when the screen is off | 10 Hz, IMU 10 Hz | pickup (motion), touch, PWR, docking |
| Off (AXP2101) | off | off; only the PMIC and RTC run | none | PWR press; docking (**verify**) |

Goes fully off: idle off the dock for 45 min, or idle off the dock with the battery below
3350 mV. A running, paused or alarming timer is never powered off. While running on a low
battery the header says LOW BATTERY instead of "ready".

Light-sleep locks (`firmware/app/main/hal_esp32.c`, `pm_update()`): no light sleep while
docked, while interacting, or during a time sync. Max CPU clock only while interacting.
Drivers hold their own locks during SPI/I2C transfers. The I2S channels are switched off
between chimes (vendored BSP patch).

## Timekeeping

- The RTC (PCF85063) holds UTC and keeps running while the puck is off, powered from the
  battery through the AXP2101. Boot loads it into the system clock.
- Docked with Wi-Fi provisioned: 5 s after boot, then every 6 h, the puck joins Wi-Fi, asks
  `pool.ntp.org`, writes the RTC and turns Wi-Fi off again (about 5–10 s). On failure it
  retries every 10 min while docked. Lifting the puck mid-sync abandons it.
- The clock step is applied on the UI thread, in the same tick that shifts the timers'
  stored end times, so a correction never changes the time left or fires an alarm.
- The time zone (POSIX TZ string, DST included) comes from provisioning. Until a puck
  has synced or its RTC was set, "ready at" stays hidden.

## Provisioning a puck

```bash
cp tools/pucks.example.csv tools/pucks.csv
```

Fill in Wi-Fi and time zone (`tools/pucks.csv` is gitignored). Examples: `CET-1CEST,M3.5.0,M10.5.0/3`
(Central Europe), `GMT0BST,M3.5.0/1,M10.5.0` (UK), `EST5EDT,M3.2.0,M11.1.0` (US Eastern),
`PST8PDT,M3.2.0,M11.1.0` (US Pacific). Then, with the puck on USB:

```bash
. ~/esp/esp-idf/export.sh && python tools/provision.py --puck 1 --port /dev/cu.usbmodem1101
```

This writes only the `puck` partition: firmware and timer state stay. Reset the puck to
apply. The Wi-Fi password is stored unencrypted on the puck.

## Budget (estimates, to be replaced by measurements)

| Part | Running, screen 70 % | Idle, screen off |
|------|----------------------|------------------|
| AMOLED, mostly black, digits + tide | 15–30 mA | ~0 (panel asleep) |
| ESP32-S3, light sleep between frames | 5–10 mA | 1–3 mA |
| IMU (low-power accel), touch, PMIC, RTC | ~1 mA | ~1 mA |
| **Total** | **~25–40 mA** | **~2–4 mA** |

200 mAh at 25–40 mA is 5–8 h of running, so the 3 h target has margin. Idle and screen
off, about 2–4 days before the 45-minute power-off kicks in anyway.

## Measuring battery life

### A. Battery log (no tools needed)

The firmware logs battery voltage and gauge percentage every 5 minutes while off the
dock, and prints the last session when docked.

1. Charge on the dock until the dock face shows `full`.
2. Lift it, set **3:00** (three quick flicks up, then fine-tune slowly) and start it. Put it down somewhere and don't touch it.
3. When the alarm has rung, or the next morning, dismiss it and put the puck back on the
   dock with USB connected to the Mac, then run `idf.py -p PORT monitor` and save the
   output (or open the monitor first and then dock it).
4. Run the parser on the saved output:

```bash
python3 tools/batlog.py monitor.txt --csv battery.csv
```

Send me the summary lines. Run 2 is the same with the puck idle (no timer), to check the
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

- Light sleep actually happens when undocked (B.2 and B.4 should be far below B.1). If
  B.4 stays above ~10 mA, something holds a PM lock: tell me and I'll add a lock dump.
- Sound still works after the I2S power patch (Snd page, and the alarm).
- Docking a powered-off puck turns it on. If not, only PWR wakes it from "off". That's
  acceptable, but the dock face then never appears after a power-off.
- The first SNTP sync logs `synced; clock moved ... ms; RTC updated`.
- Auto-rotation (`auto_rotate=1` in pucks.csv): turning the puck upside down flips the
  screen, and touches still land under the finger. The y-axis sign and the CST820 panel
  offset are assumptions until checked.
