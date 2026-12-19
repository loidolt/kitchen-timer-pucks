# Hardware test checklist

!!! warning "Read first"
    This project charges a LiPo cell. Read [Safety](safety.md) before you plug a battery in.

Tick items as you go. For anything that fails, keep the boot log (the first ~40 lines
from `idf.py monitor`) and a note or photo of what you saw; attach them if you open an issue.

## Before flashing (once per puck)

- [ ] Label on the back says **V2** (CO5300 + CST820). If it says V1, stop: the pin map and drivers here are for V2.
- [ ] Capacity printed on the cell is 200 mAh.
- [ ] Battery connector polarity matches the board marking (red to +) before plugging it in.

## Pogo wiring (once per puck, before closing the cover)

See [Power](hardware.md#power) for the header pads and the diode.

- [ ] No continuity from the VBUS or GND header pad to the neighbouring 3V3 or TXD pad.
- [ ] No wire end comes out on the display side of the header.
- [ ] With a USB cable in the puck: VBUS pad to GND reads about 5 V, and the pogo centre to
      ring reads about 0 V (the diode blocks it).
- [ ] With 5 V on the pogo (centre +, ring −) and no USB cable: the VBUS pad reads about 4.6 V.

## Phase 0: bring-up app (`firmware/bringup`)

A test app with one page per peripheral. Build it, then flash it the same way as the timer
firmware ([find the port, flash, monitor](getting-started.md#build-and-flash)):

```bash
cd firmware/bringup && idf.py build
```

```bash
idf.py -p /dev/cu.usbmodem1101 flash monitor
```

Navigation: tap the tab names at the top, or long-press BOOT for the next page.

### Info

- [ ] Every init item says `OK`.
- [ ] I2C list shows exactly: `0x15` CST820, `0x18` ES8311, `0x20` TCA9554, `0x34` AXP2101,
      `0x51` PCF85063, `0x6B` QMI8658. Note any address that is missing or marked unknown.
      (This settles the three addresses marked VERIFY in the [hardware reference](hardware.md#i2c-bus-devices-gpio14-scl-gpio15-sda).)

### LCD

- [ ] Bars read red, green, blue, white, black from left to right.
- [ ] A thin white frame is visible on **all four** screen edges. A missing edge means the
      panel offset is wrong.
- [ ] The brightness slider dims smoothly. At 0 the screen is black.
- [ ] "Sleep panel 3 s": the screen goes black, then comes back with the same content.

### Touch

- [ ] Dots appear right under your finger, including near all four edges and corners.
- [ ] The "seen" range reaches about x 0..367 and y 0..447. Note if it is offset or mirrored.
- [ ] Try a wet finger and a floury finger. Note phantom touches or missed touches.

### Keys

- [ ] Quick PWR tap: `PWR short` plus a click sound. 10 quick taps give exactly 10.
- [ ] Hold PWR 2 s: one `PWR long`, and no `PWR short` after it.
- [ ] `PMIC key short` also counts taps (diagnostic only). Note if it misses any.
- [ ] BOOT short and long are counted. BOOT long changes page.
- [ ] Hold PWR about 12 s: the puck powers off at about 10 s. Then tap PWR: does it turn on?
      Note how long you had to press.

### Pwr

- [ ] With USB power alone, `Set:` reads `100 mA, 4200 mV` and `Charge config: VERIFIED` in white.
      Record the boot log of untouched rail, warning, shutdown and CHGLED registers. Check gauge
      readings against the measured battery voltage once a cell is connected.
- [ ] With the verified cell and polarity, record measured charge current and terminal voltage
      during startup and after configuration, including the interval before firmware runs.
- [ ] Off the dock: `VBUS out`, battery between 3500 and 4200 mV, percentage plausible.
- [ ] On the dock: `VBUS in` appears in the log within about 1 s, charger says charging
      (const current), VBUS about 4600 mV (5 V less the SS14 drop). Lift it: `VBUS out`.
- [ ] After 15 min of charging, the cell is not warm to the touch.
- [ ] Note the time from about 3.7 V to `done`. Expect about 2–2.5 h.
- [ ] "Hold to power off" (long press): the screen goes dark. Then try **(a)** tapping PWR
      and **(b)**, after powering off again, placing it on the dock. Note which turns it back
      on. This decides how the "fully off" state wakes up.

### Snd

- [ ] The three beeps are clearly different volumes. Is 100 % loud enough across the kitchen
      over a range hood? Any rattle or distortion?
- [ ] "Chime" plays three notes. "Stop" cuts it off.

### IMU

- [ ] Flat, screen up: z ≈ +1.00. Screen down: z ≈ −1.00. `|a|` ≈ 1.00 whenever still.
- [ ] Hold it the way it sits on the dock and note the orientation text and which axis
      reads about ±1. Do the same upside down. (Needed to map auto-rotation.)
- [ ] Picking it up or tapping the table shows `MOTION`. Resting shows `still`.

### RTC

- [ ] A new board probably says `LOST / never set`. Press Set: it changes to `VALID` and ticks.
- [ ] Power off from the Pwr page, wait 1 min, power on: still `VALID`, about 1 min later.
- [ ] After 1 h running, `RTC vs CPU` is within ±1 s.

## Phase 1: timer core

No hardware needed. Covered by the host tests.

## Phase 2: timer app (`firmware/app`), after Phase 0 passes

- [ ] Boots to the ready screen: orange `1`, `5:00`, QUICK SET, START. Text crisp, nothing cut off
      at the edges.
- [ ] Swipe the digits up: the time grows one step per ~1 cm, with a faint click, and the
      column of times follows the finger smoothly. Swipe down:
      it shrinks. Does the direction feel natural?
- [ ] Chip `10` then START: the outline slides to `10`, START dips under the finger, the tide
      rises in. Runs, with two rising notes. Taps do nothing at once (the hint
      lights up); swipe up from the bottom edge unlocks (PAUSE, +1 MIN, +5 MIN, MORE appear).
- [ ] PWR: pause / resume / (on ready) start. Hold PWR 1.5 s: cancels.
      Paused for 2 min: the grey line breathes, the header counts up (PAUSED 2:00), and "resume
      now, ready at" shows a time 2 min later than before the pause. Do pause and resume
      glide smoothly (digits, tint, buttons), with no stutter or flicker?
- [ ] MORE: flick the wheel of minutes. Does it follow the finger, coast and settle smoothly
      (no stutter), with a click per row? ADD adds the amount in the band.
- [ ] Set the RTC and start a timer. Reset the ESP32 with EN/RESET while keeping the battery
      connected. The timer comes back running with the correct deadline. Repeat close to expiry.
- [ ] During a separate run, hold PWR for 10 s. The firmware cancels at 1.5 s, then the PMIC
      powers off at about 10 s. Turning it on again leaves it idle. Check that the wake press
      itself does not start a timer.
- [ ] Unplug the battery mid-run, reconnect after 30 s: the timer comes back **paused** with
      about the time it had (the RTC loses power with the battery, so the clock is unknown).
- [ ] Switch the puck on from "off" with a long-ish PWR press (hold until the screen lights):
      it shows the ready screen and does not start a timer.
- [ ] 20 quick PWR taps on the ready screen after leaving it alone for a minute: every tap
      counts (start / pause / resume ...).
- [ ] Let it run out: a line rises from the bottom and fills the screen (smooth, no tearing?), then the
      screen is orange and swells darker and back; chimes get louder over 90 s.
      +5 MIN snoozes, DISMISS or PWR stops it. DISMISS: the line drops away to the ready screen; +5 MIN: the colour sinks into the tide.
      MORE stops the chime while the picker is open;
      CANCEL brings it straight back. Is the first, gentle chime audible from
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

### How it feels to use

From the [UX review](ui.md#ux-review).

- [ ] On all four pucks, interrupt the dock fade by picking up the puck. Watch the number
      and charge line for a flash or tear. Repeat after a reset. Compare the four at 12 %
      in daylight and in a dark kitchen.
- [ ] Flick MORE and touch ADD before the wheel settles. Read the held minute, slide off
      once, then repeat and release on ADD. Compare the actual increment with the band.
- [ ] While the alarm rises, land a finger on DISMISS and hold past 0.4 s. It must keep
      ringing on lift. Repeat with a fresh press after 0.4 s. Try PWR during the rise and
      look for a flash as the line reverses.
- [ ] At 3 m, identify running, paused and done without touching the puck. Repeat the
      paused check while another puck's banner occupies the header.
- [ ] During a normal low-battery rundown, check that the empty notice lights a sleeping
      panel in time to read it. On a second run, dock during the notice and check that
      the puck stays on.

- [ ] Docking: the ready screen fades into the dock face and the screen dims smoothly (no
      step). The line across the number sits at the battery level; the part below it is brighter.
- [ ] Dock face at 12 %: is the number readable from 2 m in daylight, and not a glow in a
      dark kitchen at night? Note a better level if not.
- [ ] Running screen (70 %) under the brightest light in the kitchen, from 3 m and from 45°
      to the side: can you read the time?
- [ ] The tide tint: visible at all at 70 %? If the panel crushes it to black, say so.
- [ ] Set 1 h on the drum: it reads `1h00`, and `59:00` shows `1h00` as the next value.
- [ ] Watch a timer count through 9:20, 9:19 ... 9:10: the digits stay in place.
- [ ] With wet fingers, set each QUICK SET tile five times and tap START five times. Count
      wrong tiles, missed taps and taps that register twice (a double tap on START must not
      add time; a double tap on QUICK SET must not set 45 or 60 MIN; one on BACK must not start).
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
- [ ] Alarm swell from 3 m: noticeable in the corner of the eye? Unpleasant up close?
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

## Phase 3: power and time (`firmware/app`), after Phase 2 passes

- [ ] Provision each puck ([`tools/provision.py`](power.md#provisioning-a-puck)). After a reset, each shows its own number
      and colour.
- [ ] On the dock with Wi-Fi provisioned: within about 15 s the monitor logs
      `synced; clock moved ... ms; RTC updated`, and "ready at" shows the right local time.
- [ ] Start a timer on an unset clock, dock and sync. Check the remaining time and reset after
      success. It should resume running. Repeat with a reset during sync. Recovery should either
      preserve the deadline or show the saved remainder paused.
- [ ] Sound still works (chimes, drum clicks) after the I2S power patch.
- [ ] Battery log run A from [Power and time](power.md#a-battery-log-no-tools-needed): a 3 h timer off the dock. Keep
      the `tools/batlog.py` summary.
- [ ] With USB disconnected, compare panel-off current before and after a chime. Under panel wake,
      Wi-Fi and NVS activity, exercise the keys and dock the puck. Record the serial log of maximum
      key age and minimum free stack bytes for LVGL, input and audio.
- [ ] Optional current measurements B.1–B.5 from [Power and time](power.md#b-current-optional-needs-a-multimeter).
- [ ] Idle off the dock for 45 min: the puck switches itself off. PWR turns it back on.
      Does putting it on the dock also turn it on?
- [ ] Firmware update over Wi-Fi ([Update over Wi-Fi](getting-started.md#update-over-wi-fi)):
      Settings > FIRMWARE UPDATE shows an address and code within about 15 s. The page loads in a
      browser. A wrong code is refused; three wrong codes change the code on screen.
- [ ] Upload `build/puck.bin` from a change you can see (for example a bumped version). The bar
      fills, the puck restarts, and after 20 s the monitor logs `new firmware confirmed`. Settings,
      QUICK SET times and provisioning are unchanged.
- [ ] Upload `firmware/bringup/build/bringup.bin`: refused as the wrong project. Upload a
      truncated file (`head -c 500000 build/puck.bin > /tmp/half.bin`): refused, the puck keeps
      running the old firmware.
- [ ] Rollback: upload, then press reset within 20 s of the restart. The puck comes back on the
      previous firmware (monitor: `running ... from ota_0` or `ota_1`, the one before).
- [ ] Enable ROTATE SCREEN in Settings. Turn the puck upside down and test all four touch corners
      before and after panel sleep. The provisioned `auto_rotate` default applies until local settings are saved.

## Phase 4: polish (`firmware/app`)

- [ ] Each puck plays its own chime (Rise, Ding-dong, Cascade, Knock-knock). Can you tell
      them apart from the next room? Is the speaker loud and clean enough at LOUD?
- [ ] BOOT long press on the ready screen opens settings. Each row toggles; ALARM VOLUME plays
      a preview. Settings stay after unplugging.
- [ ] Settings list scrolls with a wet finger without toggling the row under it; HEAR OTHER
      PUCKS is reachable. BRIGHTNESS LOW / MEDIUM / HIGH visibly dims at once; LOW is still
      readable on the dock face in a bright kitchen; the alarm is full brightness on LOW.
- [ ] QUICK SET TIMES: change a tile (e.g. 4 -> 13 MIN) and SAVE; it sorts into place.
      QUICK SET on the ready screen shows it and sets it. Survives unplugging. RESET restores 4..60.
- [ ] FLIP TO PAUSE on: put a running puck face down for a second: it pauses. Face down while
      it alarms: it dismisses. A quick tumble does nothing.
- [ ] Alarm sync: two pucks, one on the dock. Let the other one's alarm go off (on the dock
      or off it): the docked one chimes softly every 8 s and shows "PUCK n IS DONE" in that
      puck's colour. Dismissing stops it within a few seconds.
- [ ] Repeat during SNTP with the AP on channel 6 and the listener on channel 1. Record the
      time to a banner and to its disappearance after dismissal, including a dismissal during sync.
- [ ] With HEAR OTHER PUCKS off, nothing happens on the docked puck.
