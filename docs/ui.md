# UI: direction B, "Big Type"

Chosen 2026-11-27 from three directions (mockup canvas: "Kitchen puck UI directions" in
Claude artifacts, https://claude.ai/artifact/DMbE5KX3Fme4J4RzT7JvHM).

Code: `ui/src/ui_bigtype.c` (screen), `ui/src/app.c` (controller and screen policy).
Fonts: Barlow Condensed (SIL OFL, `assets/fonts/`), converted by `tools/gen_fonts.sh`.

## Screens

| Screen | When | Touch | PWR |
|--------|------|-------|-----|
| Ready | idle, setting, just dismissed | swipe the digits up/down (up = more), chips 1/3/5/10/15/30 set the time, START runs it | start the time shown |
| Running, locked | timer running, 4 s after start / 8 s after last touch | everything ignored except a swipe up from the bottom edge | pause |
| Running, unlocked | after the unlock swipe | PAUSE, +1 MIN, +5 MIN | pause |
| Paused | paused | RESUME; HOLD TO CANCEL (long press) | resume |
| Alarm | done | +1 MIN, +5 MIN, DISMISS (bottom third) | dismiss |
| Dock face | idle on the dock for 10 s | any touch wakes | wakes only |
| Off | idle 2 min off the dock, 5 min on it | any touch wakes | wakes only |

PWR long press (1.5 s) cancels a run or dismisses an alarm. BOOT short: +1 min while
running/paused/alarming, otherwise starts the ready time.

## Screen policy (app.c)

| Situation | Brightness |
|-----------|-----------|
| Alarm | 100 % |
| Running or paused | 100 % for 30 s after a touch or press, then 70 % |
| Idle off the dock | 100 %, 35 % after 30 s, off after 2 min, whole puck off after 45 min |
| Idle on the dock | 100 %, dock face at 12 % after 10 s, off after 5 min |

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
