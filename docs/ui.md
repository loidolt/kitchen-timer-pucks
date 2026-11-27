# UI: direction B, "Big Type"

Chosen 2026-11-27 from three directions (mockup canvas: "Kitchen puck UI directions" in
Claude artifacts, https://claude.ai/artifact/DMbE5KX3Fme4J4RzT7JvHM).

Code: `ui/src/ui_bigtype.c` (screen), `ui/src/app.c` (controller and screen policy).
Fonts: Barlow Condensed (SIL OFL, `assets/fonts/`), converted by `tools/gen_fonts.sh`.

## Screens

| Screen | When | Touch | PWR |
|--------|------|-------|-----|
| Ready | idle, setting, just dismissed | swipe the digits up/down (up = more), chips 1/3/5/10/15/30 set the time, START runs it | start the time shown (also during the 5 s "DONE" after a dismiss) |
| Running, locked | timer running, 4 s after start / 8 s after last touch | everything ignored except a swipe up from the bottom edge | pause |
| Running, unlocked | after the unlock swipe | PAUSE, +1 MIN, +5 MIN | pause |
| Paused | paused | RESUME; HOLD TO CANCEL (long press) | resume |
| Alarm | done | +1 MIN, +5 MIN, DISMISS (bottom third) | dismiss |
| Dock face | idle on the dock for 10 s | any touch wakes | wakes only |
| Off | idle 2 min off the dock, 5 min on it; paused 10 min | may wake (not guaranteed: the CPU sleeps) | wakes only |

| Settings | BOOT long press on the ready screen | tap a row to toggle / cycle; DONE | closes |

PWR long press (1.5 s) cancels a run or dismisses an alarm. BOOT short: +1 min while
running/paused/alarming, otherwise starts the ready time.

## Settings (saved on the puck; override the provisioned defaults)

| Row | Values | Notes |
|-----|--------|-------|
| 24-HOUR CLOCK | ON / OFF | "ready 18:42" vs "ready 6:42" |
| ALARM VOLUME | SOFT / NORMAL / LOUD | 60 / 85 / 100 % of the escalation schedule (linear amplitude, same on the device and in the simulator). Plays a preview |
| FLIP TO PAUSE | ON / OFF | face down for 0.7 s: pauses a run, dismisses an alarm |
| AUTO-ROTATE | ON / OFF | flips the screen when held upside down (verify on hardware) |
| OTHER PUCKS | ON / OFF | chime softly and show a banner when another puck's alarm goes off |

Settings close after 30 s without a touch, or on any button.

## Chimes (core/src/chime.c)

Escalation (app.c `alarm_step()`): 35 % every 4 s, 55 % every 2.5 s after 20 s, 75 % every
1.5 s after 45 s, 100 % twice in a row after 90 s, one 40 % reminder a minute from 10 min
to 1 h. A chime is never restarted before all its notes have been struck, so at the top
level the pattern runs back to back.

Bell synth: four partials (1, 2, 2.76, 5.4 x), each note rings past the next one.
Pentatonic, so two pucks ringing together still sound fine.

| Puck | Name | Pattern |
|------|------|---------|
| 1 | Rise | C E G C, even steps up |
| 2 | Ding-dong | E C, slow doorbell |
| 3 | Cascade | A G E C, quick run down |
| 4 | Knock-knock | G G D, da-da-DING |

Listen on the Mac: `build/sim/puck_sim --headless --run "chimewav 0 rise.wav"` (each file
plays the pattern at gentle, urgent and full volume).

## Alarm sync

When a puck's alarm goes off it broadcasts over ESP-NOW (channel 1), repeating every 5 s
until dismissed (or until it gives up after 1 h). Pucks **on the dock** listen (the radio costs ~100 mA, free on the dock).
They play the ringing puck's own chime at low volume every 8 s for up to 3 min, and show
a "PUCK 3 IS DONE" pill in its colour. If the stop message is lost, they give up after 15 s
of silence. A puck whose screen was dark or on the dock face lights up at 60 % for the
banner but stays "asleep": the first touch or PWR press only wakes it. Never needed for
the timers to work.

## Screen policy (app.c)

| Situation | Brightness |
|-----------|-----------|
| Alarm | 100 %. Left alone for 1 h (when the chimes stop), the timer returns to idle |
| Running | 100 % for 30 s after a touch or press, then 70 % |
| Paused | as running; off after 10 min untouched, whole puck off after 45 min off the dock (comes back paused) |
| Idle off the dock | 100 %, 35 % after 30 s, off after 2 min, whole puck off after 45 min |
| Idle on the dock | 100 %, dock face at 12 % after 10 s, off after 5 min |
| Settings open | 100 % until they close (30 s untouched) |
| Battery nearly empty (under 3350 mV for 5 s, idle or paused, off the dock) | header says BATTERY EMPTY for 3 s, then the puck switches off |

Burn-in: the whole screen drifts by up to 2 px each minute (6 px on the dock face), never
during the alarm or while someone is using it.

## Differences from the mockup

- The drum puts larger values **below** the big digits, so swiping up adds time (the
  mockup had them above).
- Paused digits are solid grey, and the dock-face number is solid dim grey. LVGL can't
  draw outlined text.
- Chips set the time; START or PWR then runs it. One extra tap, but a floury fingertip on
  the wrong chip can't start a timer.
- New screen: "Running, unlocked" (PAUSE, +1 MIN, +5 MIN).
- The alarm blinks between the full colour and a darker shade twice a second, not on/off.
- A faint click sounds for each drum detent.
- The drum accelerates: a slow drag moves one step per ~36 px, and a quick flick counts up to
  4x. 5 min to 3 h takes about three flicks.
