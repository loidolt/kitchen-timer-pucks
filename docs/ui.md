# UI: direction B, "Big Type"

Chosen from three mockup directions.

Code: `ui/src/ui_bigtype.c` (screen), `ui/src/app.c` (controller and screen policy).
Fonts: Barlow Condensed (SIL OFL, `assets/fonts/`), converted by `tools/gen_fonts.sh`.

## Screens

<div class="shots" markdown>
<figure markdown>
![Ready screen](img/sim/ready.png)
<figcaption>Ready</figcaption>
</figure>
<figure markdown>
![QUICK SET page](img/sim/quick_set.png)
<figcaption>QUICK SET</figcaption>
</figure>
<figure markdown>
![Running, locked](img/sim/running_locked.png)
<figcaption>Running, locked</figcaption>
</figure>
<figure markdown>
![Running, unlocked: PAUSE, +1 MIN, +5 MIN, MORE](img/sim/running_unlocked.png)
<figcaption>Running, unlocked</figcaption>
</figure>
<figure markdown>
![Add-time picker](img/sim/picker.png)
<figcaption>MORE: add-time picker</figcaption>
</figure>
<figure markdown>
![Paused](img/sim/paused.png)
<figcaption>Paused</figcaption>
</figure>
<figure markdown>
![Alarm rising in](img/sim/alarm_rise.png)
<figcaption>Alarm, rising in</figcaption>
</figure>
<figure markdown>
![Alarm](img/sim/alarm.png)
<figcaption>Alarm</figcaption>
</figure>
<figure markdown>
![Dock face](img/sim/dock.png)
<figcaption>Dock face</figcaption>
</figure>
<figure markdown>
![Settings](img/sim/settings.png)
<figcaption>Settings</figcaption>
</figure>
</div>

| Screen | When | Touch | PWR |
|--------|------|-------|-----|
| Ready | idle, setting, just dismissed | swipe the digits up/down (up = more): the column follows the finger and glides back onto the value when it lifts. QUICK SET opens the page of preset times, START runs the time shown. Both dip under the finger | start the time shown (also during the 5 s "DONE" after a dismiss) |
| QUICK SET | QUICK SET on the ready screen | eight big tiles, 4/8/10/15/20/30/45/60 MIN until changed in Settings; an outline in the puck's colour marks the one matching the time set. A tile sets that time and goes back to the ready screen (the new time rolls in from the side it sits on); it never starts it. BACK changes nothing. Closes by itself after 10 s untouched, or on anything that leaves the ready screen (dock face, Settings, screen off). A tap that registers twice cannot set the tile that appears under QUICK SET, nor reach START under BACK | start the time shown (closes it) |
| Running, locked | timer running: at once after any start, and 8 s after the last touch | everything ignored except a swipe up from the bottom edge. Any touch lights the "swipe up to unlock" hint for 1.5 s | pause |
| Running, unlocked | after the unlock swipe | PAUSE, +1 MIN, +5 MIN, MORE (picker) | pause |
| Paused | paused | RESUME; HOLD TO CANCEL (1 s: the puck colour fills the button, turning the words black; let go early to keep the pause). The tide's line stays where the time stopped, grey, breathing slowly; the header counts the pause from the press (PAUSED 0:07, PAUSED 12:40, PAUSED 1h05); under the time, "resume now, ready at 6:42" moves later as the pause goes on (needs the clock) | resume |
| Alarm | done | +1 MIN, +5 MIN, MORE (picker: snooze for any time), DISMISS (bottom third). Touch is ignored for the first 0.4 s | dismiss |
| Add-time picker | MORE on either screen above | flick or drag the wheel of minutes (1 to 120); it coasts and settles on a row, with a click per row. Tap a row to jump to it. ADD adds the amount in the band (over the alarm: snoozes that long); CANCEL adds nothing. Opens on the last amount added (10 min at first). Closes by itself after 10 s untouched, or when the timer changes state. Over the alarm the chime stops while it is open, and comes back on CANCEL, when it closes by itself, or 15 s after the last touch at most | pause / dismiss (closes it) |
| Dock face | idle on the dock for 10 s (the ready screen fades down as the number fades up, 0.6 s) | any touch wakes (a quick fade back) | wakes only |
| Off | idle 2 min off the dock, 5 min on it; paused 10 min | may wake (not guaranteed: the CPU sleeps) | wakes only |
| Settings | BOOT long press on the ready screen | the rows scroll (five and a sliver of the sixth in view, a thin bar on the right); tap a row to toggle / cycle; DONE stays put | closes |
| Edit QUICK SET | QUICK SET TIMES in Settings | the eight tiles; tap one to change it. RESET puts back 4..60 at once; DONE returns to Settings. The tile just saved is outlined where it sorted to | closes Settings |
| Edit a tile | a tile on Edit QUICK SET | the add-time wheel of minutes (1 to 120), opened on the tile's time, header TILE n, "was 15 min" under it. SAVE keeps the new time and re-sorts the tiles; CANCEL changes nothing | closes Settings |

PWR long press (1.5 s) cancels a run or dismisses an alarm; on the ready screen it clears
"rang at". BOOT short: +1 min while running/paused/alarming, otherwise starts the ready time.

Pausing and resuming (by touch or PWR) animate for 0.3 s: the digits glide to their new
place and colour, the tide changes tint, PAUSE turns into RESUME in place, and the new
buttons fade and rise in. A quick pause-resume reverses from mid-way.

Starting a run (START or PWR on the ready screen), the tide's line rises from the bottom
to its starting height in 0.55 s, under the time, while the chips, START and the
neighbouring values fade away; the unlock hint comes in once START has gone.

When the time runs out with the screen in view (or the alarm switches it on), the tide's
line comes back: it rises from the bottom to the top in 0.7 s, fast at first and slowing
as it arrives, filling the screen with the puck's colour behind a lighter edge. The digits
turn from white to black exactly where the line has passed. Back from the picker, or
after a reset mid-alarm, the alarm screen is simply there. Touch still counts from 0.4 s,
mid-rise.

Leaving the alarm uses the same line, in 0.5 s. DISMISS drops it from the top to the
bottom: the ready screen appears above it, the digits black while still under the colour,
and taps are ignored until it has gone (a second tap on DISMISS would otherwise land on
START). A snooze drops it only to where the new run's tide begins, under the header, as
the colour thins into the tide's tint.

A press that begins in the first 0.4 s of an alarm stays ignored when the finger lifts.
A finger already down on the previous screen must also lift before using alarm controls.
PWR works throughout the rise. Dismissing or snoozing mid-rise takes over the line at
its current height. Each new run and snooze locks immediately, including a PWR restart
while the previous run's eight-second unlock would still have been active. A tap on
the locked screen restores full brightness and lights the swipe hint.
On the unlocked screen a finger still down counts as activity. PAUSE can be pressed
near the old relock deadline and released after it. If time expires with the running
picker open, the wheel closes and the normal alarm rise begins.

On the picker, pressing ADD stops a coasting wheel at the minute currently in the band.
Lifting on ADD confirms that amount. Sliding off leaves the picker open. Returning to
the same run keeps its controls unlocked. Closing the picker by touch or tapping DONE
in Settings absorbs a repeat tap within 24 px of the same point for 0.35 s, so it
cannot hit the control behind the menu.

The same idea runs through HOLD TO CANCEL: the fill has a lighter leading edge and the
words turn black where it has reached.

Every other change of screen is instant.

### Ready screen layout (368 x 448 px, 12.7 px per mm)

| Element | y | Size | Notes |
|---------|---|------|-------|
| Header: puck number, status line | 10 | 50 px band | "swipe to set", "DONE", "LOW BATTERY", "rang at 5:40" |
| Value above (smaller) | 54 | 56 px digits | empty at the minimum |
| The time | 104 | 168 px digits (150 px from 10 h) | |
| Value below (larger) | 238 | 56 px digits | empty at the maximum |
| QUICK SET | 292 | 336 x 58 px (26.5 x 4.6 mm), grey outline | opens the preset page |
| START | 360 | 336 x 78 px (26.5 x 6.1 mm) | |

Every button dips under the finger (in by 3 px, its fill darker or lighter, an outlined one
faintly tinted) and fires only if the finger lifts on it: a swipe that slides off does
nothing (so the unlock swipe, done on the wrong screen, cannot start a timer).

### QUICK SET page layout

| Element | y | Size | Notes |
|---------|---|------|-------|
| Header: puck number, "QUICK SET" | 10 | 50 px band | in the puck's colour |
| Tiles, 2 columns x 4 rows | 58 | 164 x 68 px (12.9 x 5.4 mm), 8 px apart | 56 px digits, "MIN" after them on the baseline |
| BACK | 364 | 336 x 70 px | outlined |

The preset tiles replaced a row of six 51 x 58 px chips (1/3/5/10/15/30) under the time:
too small and too close together for a wet fingertip. Two taps to a preset, but each
target is over twice the size.

### How times are written

Under an hour `M:SS` ("9:15", "59:59"). An hour or more `HhMM` ("1h00", "12h30"), minutes
rounded up. The "h" is what keeps one hour ("1h00") and one minute ("1:00") apart. The
digits are equal-width and unkerned in every font (`tools/font_tabular.py`), so the time,
and numbers in text ("ready at 5:40", the picker's "new time"), do not shift sideways as
they count. When the time gains or loses a character (10:00 to 9:59, 59:59 to 1h00), its
right end stays put at the change and it glides back to centre over 0.4 s; the switch to
the smaller hours face glides down too. The alarm counts up with a minus sign ("−2:15" = done 2 min 15 s ago), to at
most −59:59.

### Sounds besides the alarm

| When | Sound |
|------|-------|
| Start, resume, snooze | two quick notes up (G C) |
| Pause | the same two notes down (C G) |
| Cancel a run or a pause | one low note (C) |
| Paused, every 60 s while the screen is on (10 min) | the same soft note twice (E E) |
| Each drum step, the unlock swipe | a faint click |

Cues and clicks are soft, near-pure tones (G5 C6, C5, E5, a 1.4 kHz click) at about half
the level of the first build, whose bell tones at 1.5–2.4 kHz sounded harsh on the small
speaker. Alarm chimes keep the bell. The speaker stays powered for 2 s after a sound, so
a run of clicks plays without the amplifier switching on for each one.

A press on PWR changes state without anyone looking at the screen, and there are no
haptics: the cue is the only feedback. The reminder exists because a timer paused by
accident (a grip on the side button) would otherwise sit silent and never ring. Cues
follow the ALARM VOLUME setting. Dismissing an alarm makes no sound: the silence is the
feedback.

### An alarm nobody answered

After an hour the alarm gives up and the timer goes idle. The ready screen header and the
dock face then say "rang at 5:40" (in place of the hint / the battery level) until the
next start or a PWR long press. It is saved with the timer state, so it survives the puck
switching itself off. Needs a valid clock.

## Settings (saved on the puck; override the provisioned defaults)

| Row | Values | Notes |
|-----|--------|-------|
| ALARM VOLUME | SOFT / NORMAL / LOUD | 60 / 85 / 100 % of the escalation schedule (linear amplitude, same on the device and in the simulator). Plays a preview |
| BRIGHTNESS | LOW / MEDIUM / HIGH | 45 / 70 / 100 % of every level in the screen policy (never under 4 %); the alarm and the empty-battery notice stay full. Shows at once |
| QUICK SET TIMES | › | opens Edit QUICK SET. Whole minutes 1..120, always in ascending order, saved apart from the other settings (key `quick`) |
| 24-HOUR CLOCK | ON / OFF | "ready at 18:42" vs "ready at 6:42" |
| FLIP TO PAUSE | ON / OFF | face down for 0.7 s: pauses a run, dismisses an alarm |
| ROTATE SCREEN | ON / OFF | flips the screen when held upside down (verify on hardware) |
| HEAR OTHER PUCKS | ON / OFF | chime softly and show a banner when another puck's alarm goes off |
| FIRMWARE UPDATE | › | joins Wi-Fi and shows the address to open and a 4-digit code: see [Update over Wi-Fi](getting-started.md#update-over-wi-fi) |

A failed timer or settings write shows CHANGES NOT SAVED. The puck retries every five seconds.
A normal idle shutdown waits for a successful save. Critical battery shutdown still takes priority.

Settings close after 30 s without a touch (scrolling and the wheel count), or on any button;
the QUICK SET editor closes with them, unsaved tile changes dropped. The FIRMWARE UPDATE page
waits 10 min instead, keeps the puck fully awake while open, and cannot be left (BACK hidden,
buttons ignored) while an upload is being written. Settings saved by
older firmware (version 1) keep their values and start at HIGH brightness.
When the battery gauge has no reading, the information line shows the puck and clock status.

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

Listen on your computer: `build/sim/puck_sim --headless --run "chimewav 0 rise.wav"` (each file
plays the pattern at gentle, urgent and full volume).

## Alarm sync

When a puck's alarm goes off it broadcasts over ESP-NOW (channel 1), repeating every 5 s
until dismissed (or until it gives up after 1 h). Pucks **on the dock** listen (the radio costs ~100 mA, free on the dock).
They play the ringing puck's own chime at low volume every 8 s for up to 3 min, and show
a "PUCK 3 IS DONE" pill in its colour in place of the header (never over the time). If the stop message is lost, they give up after 15 s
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
| Battery nearly empty (under 3350 mV for 5 s, idle or paused, off the dock) | header says EMPTY: PUT ON DOCK for 3 s, then the puck switches off |
| Battery under 15 %, off the dock | header says LOW BATTERY (ready and running) |

The BRIGHTNESS setting scales these levels (alarm and empty notice excepted).
Brightness goes up at once (a touch, the alarm) and comes down over about half a second.
The three-second empty-battery notice also appears in Settings and lights an idle or
paused screen that was dark. On a sleeping puck the first touch or PWR press still only
wakes it. Docking during the notice clears the warning and cancels the pending shutdown.

Burn-in: the whole screen drifts by up to 2 px each minute (6 px on the dock face), never
during the alarm or while someone is using it. The widest time ("−58:59") leaves about
13 px to each edge.

The tide (the tinted fill that sinks as time runs out) stays below the 50 px header.
The fill extends past the edges of the glass so the burn-in shift carries the line and
text together without uncovering a black strip along the side or bottom.

The dock face shows the puck number in the puck's colour at 60 %, on a 12 % screen. The
number is also the charge gauge: a faint tide fills from the bottom with the tide's thin
line on top, at the number's foot when empty and at its top when full, and the part of
the number under the line is in full colour. It only repaints when the level changes.
The number, charge line and caption fade together. Picking up the puck during that
fade reverses it from the current brightness mix. An unavailable percentage leaves
the number in its dim colour and the caption reads "on dock". A saved "rang at" time
still takes priority.

### Colours

<div class="shots" markdown>
<figure markdown>
![Puck 1 ready screen](img/sim/puck1.png)
<figcaption>Puck 1</figcaption>
</figure>
<figure markdown>
![Puck 2 ready screen](img/sim/puck2.png)
<figcaption>Puck 2</figcaption>
</figure>
<figure markdown>
![Puck 3 ready screen](img/sim/puck3.png)
<figcaption>Puck 3</figcaption>
</figure>
<figure markdown>
![Puck 4 ready screen](img/sim/puck4.png)
<figcaption>Puck 4</figcaption>
</figure>
</div>

Text: `FFFFFF` the time and button labels, `B0B0B0` secondary (status line, paused time,
quiet buttons), `8A8A8A` hints and small print, `6A6A6A` the drum's neighbouring values.
Surfaces: `1E1E1E` filled, `4A4A4A` outline. The puck's colour is the only colour, plus
`FF6B6B` for battery warnings.

## UX review

A UX audit run in the simulator led to: hours as "1h10", equal-width
digits, the larger START and chips, locking at once after a touch start, sound cues and
the paused reminder, the banner in the header, the tide below the header, slide-off
cancelling a button, the lit unlock hint, the 0.4 s alarm touch guard, "rang at", the
coloured dock face, and the wording of the status line and settings.

The follow-up simulator pass covered all nine view modes, clock and battery loss,
picker and alarm interruptions, and reset. The six preset positions, unlock hint,
paused header, alarm reveal and 12 % dock brightness were retained for the board trial.

<div class="shots" markdown>
<figure markdown>
![ADD held after catching the visible minute during a flick](img/sim/picker_caught.png)
<figcaption>The picker holds the selected minute until release.</figcaption>
</figure>
</div>

## Differences from the mockup

- The drum puts larger values **below** the big digits, so swiping up adds time (the
  mockup had them above).
- Paused digits are solid grey. The dock-face number uses the puck colour, with a
  brighter portion below the charge line.
- Presets (on the QUICK SET page) set the time; START or PWR then runs it. One extra tap,
  but a floury fingertip on the wrong tile can't start a timer.
- New screen: "Running, unlocked" (PAUSE, +1 MIN, +5 MIN).
- Hours are written "1h10", not "1:10".
- The alarm swells smoothly between the full colour and a darker shade, once a second (eased,
  no hard edge), not on/off.
- A faint click sounds for each drum detent.
- The drum steps half-way to the next detent (so the column, which follows the finger, is
  never more than half a step off its value). At a step the new value takes over where the
  old one was drawn and eases into place over ~110 ms, so steps never show as a jump. It accelerates: a slow drag moves one step per ~36 px, and a quick flick counts up to
  4x. 5 min to 3 h takes about three flicks.
