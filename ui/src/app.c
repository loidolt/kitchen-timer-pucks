#include "app.h"

#include <stdlib.h>
#include <string.h>

#include "kt/alarm.h"
#include "kt/chime.h"
#include "lvgl.h"
#include "ui.h"

#define TICK_MS 50
#define PERSIST_KEY "timer"
#define RUNNING_SAVE_EVERY_MS (60 * 1000)  // keeps the "clock lost" fallback fresh
#define INTERACTION_ACTIVE_MS (30 * 1000)

static kt_timer_t s_timer;
static lv_timer_t *s_tick;
static app_view_t s_view;
static int64_t s_last_save_ms;
static bool s_timer_dirty, s_settings_dirty;
static uint32_t s_timer_attempt, s_settings_attempt;
#define SAVE_RETRY_MS 5000
static int64_t s_last_interaction_ms;
static int64_t s_next_chime_ms;
static int64_t s_next_pause_remind_ms;
static int s_brightness = -1;
static bool s_display_on = true;
static bool s_power_off_sent;
static bool s_critical;            // battery below the critical level right now
static uint32_t s_critical_since;  // lv tick (monotonic) when that began
static bool s_hushed;              // the add-time picker is open over the alarm: no chime
static uint32_t s_hush_since;      // lv tick of the last picker touch while hushed

#define SETTINGS_KEY "settings"
#define SETTINGS_VERSION 2
static app_settings_t s_set;
static bool s_settings_open;
static bool s_update_open;  // Settings > FIRMWARE UPDATE, inside Settings

// QUICK SET times: their own record, so changing them never resets the settings.
#define QUICK_KEY "quick"
#define QUICK_VERSION 1
typedef struct {
    uint8_t version;
    uint8_t min[APP_QUICK_COUNT];  // ascending, 1..APP_QUICK_MAX_MIN
    uint8_t reserved[3];
} quick_t;
static const uint8_t k_quick_default[APP_QUICK_COUNT] = {4, 8, 10, 15, 20, 30, 45, 60};
static quick_t s_quick;

// Screen brightness for LOW / MEDIUM / HIGH, as a share of each level in screen_policy().
static const int k_bright_pct[3] = {45, 70, 100};
#define BRIGHT_MIN_PCT 4  // the scaled dock face must stay readable

typedef struct {
    bool active;
    int64_t first_ms, last_ms, next_chime_ms;
} peer_t;
static peer_t s_peer[5];  // index = puck id 1..4
static int64_t s_next_announce_ms;
#define ANNOUNCE_EVERY_MS 5000

// ---- Chimes -------------------------------------------------------------------------
// One recognisable pattern per puck (core/src/chime.c), louder and more often as the
// alarm goes on.

typedef struct {
    int volume;
    int period_ms;
    int repeats;
} alarm_step_t;

static alarm_step_t alarm_step(kt_alarm_level_t level)
{
    switch (level) {
    case KT_ALARM_GENTLE: return (alarm_step_t){35, 4000, 1};
    case KT_ALARM_NOTICE: return (alarm_step_t){55, 2500, 1};
    case KT_ALARM_URGENT: return (alarm_step_t){75, 1500, 1};
    case KT_ALARM_MAX: return (alarm_step_t){100, 1500, 2};
    case KT_ALARM_REMINDER: return (alarm_step_t){40, 60000, 1};
    default: return (alarm_step_t){0, 0, 0};
    }
}

// Alarm volume setting: the escalation schedule above is "loud".
static int scaled(int volume)
{
    static const int pct[3] = {60, 85, 100};
    return volume * pct[s_set.volume < 3 ? s_set.volume : 1] / 100;
}

static void play_pattern(const kt_chime_t *c, int volume, int repeats)
{
    hal_note_t buf[16];
    size_t n = 0;
    for (int r = 0; r < repeats; r++) {
        for (size_t i = 0; i < c->count && n < 16; i++) buf[n++] = c->notes[i];
    }
    hal_audio_play(buf, n, scaled(volume));
}

static void play_chime(int volume, int repeats)
{
    play_pattern(kt_chime(hal_puck_config()->chime), volume, repeats);
}

// ---- Cues ---------------------------------------------------------------------------
// There are no haptics, and a press on PWR changes state without anyone looking: every
// change someone causes makes a short sound. Rising = going, falling = stopped. Without
// them a timer paused by a grip on the side button would sit there silently and never ring.

// Cues are soft tones an octave below the chimes, about half the old level: on hardware the
// bell cues at 1.5-2.1 kHz and volume 35 were harsh and too loud for a press.
static void play_cue(const hal_note_t *notes, size_t n)
{
    hal_audio_play(notes, n, scaled(18));
}

static void cue_for(kt_state_t before, kt_state_t after)
{
    static const hal_note_t go[] = {{784, 70, KT_NOTE_SOFT}, {1047, 130, KT_NOTE_SOFT}};    // G5 C6
    static const hal_note_t hold[] = {{1047, 70, KT_NOTE_SOFT}, {784, 130, KT_NOTE_SOFT}};  // C6 G5
    static const hal_note_t off[] = {{523, 160, KT_NOTE_SOFT}};                            // C5
    if (before == after) return;
    if (after == KT_STATE_RUNNING) play_cue(go, 2);  // start, resume, snooze
    else if (after == KT_STATE_PAUSED) play_cue(hold, 2);
    else if (after == KT_STATE_IDLE && (before == KT_STATE_RUNNING || before == KT_STATE_PAUSED)) play_cue(off, 1);
}

// Paused and forgotten is the one way a timer never rings: say so once a minute, softly,
// for as long as the screen stays on.
static void run_paused_reminder(int64_t now)
{
    static const hal_note_t remind[] = {{659, 110, KT_NOTE_SOFT}, {659, 200, KT_NOTE_SOFT}};  // E5 E5
    if (s_timer.state != KT_STATE_PAUSED || !s_display_on) return;
    if (now < s_next_pause_remind_ms) return;
    hal_audio_play(remind, 2, scaled(13));
    s_next_pause_remind_ms = now + APP_PAUSED_REMIND_EVERY_MS;
}

// Another puck's alarm: its own chime, softly, every few seconds, for a few minutes.
static void run_peer_sound(int64_t now)
{
    if (!s_set.peers || s_timer.state == KT_STATE_ALARMING) return;
    for (int id = 1; id <= 4; id++) {
        peer_t *p = &s_peer[id];
        if (!p->active) continue;
        if (now - p->last_ms > APP_PEER_EXPIRE_MS) {
            p->active = false;  // lost its "stopped" message: give up quietly
            continue;
        }
        if (now >= p->next_chime_ms && now - p->first_ms < APP_PEER_CHIME_FOR_MS) {
            hal_peer_t info = {0};
            const unsigned chime = hal_peer_get(id, &info) ? info.chime : (unsigned)(id - 1);
            play_pattern(kt_chime(chime), 25, 1);
            p->next_chime_ms = now + APP_PEER_CHIME_EVERY_MS;
            return;  // one at a time
        }
    }
}

static int active_peer(void)
{
    if (!s_set.peers) return 0;
    for (int id = 1; id <= 4; id++) {
        if (s_peer[id].active) return id;
    }
    return 0;
}

static void run_alarm_sound(int64_t now)
{
    if (s_timer.state != KT_STATE_ALARMING) return;
    // Quiet while someone picks a snooze time, but never for long: a picker left open
    // must not silence the alarm.
    if (s_hushed && lv_tick_get() - s_hush_since < APP_ALARM_HUSH_MS) return;
    if (s_hushed) {
        s_hushed = false;
        s_next_chime_ms = now;
    }
    const alarm_step_t step = alarm_step(kt_alarm_level(kt_timer_overdue_ms(&s_timer, now)));
    if (step.period_ms == 0 || now < s_next_chime_ms) return;
    play_chime(step.volume, step.repeats);
    // Never restart before the pattern has been struck in full (its last note may still
    // ring): at the top level that makes the chime continuous instead of cut short.
    const kt_chime_t *c = kt_chime(hal_puck_config()->chime);
    int pattern_ms = 0;
    for (size_t i = 0; i < c->count; i++) pattern_ms += c->notes[i].dur_ms;
    pattern_ms *= step.repeats;
    s_next_chime_ms = now + (step.period_ms > pattern_ms ? step.period_ms : pattern_ms);
}

// ---- Core plumbing ----------------------------------------------------------------

static void save(int64_t now)
{
    kt_saved_t snap;
    kt_timer_save_with_clock(&s_timer, now, hal_time_valid(), &snap);
    s_timer_attempt = lv_tick_get();
    s_timer_dirty = !hal_persist_save(PERSIST_KEY, &snap, sizeof snap);
    if (!s_timer_dirty) s_last_save_ms = now;
}

static void apply_result(unsigned r, int64_t now)
{
    if (r & KT_R_PERSIST) save(now);
    if (r & KT_R_ALARM_START) {
        s_next_chime_ms = now;  // first chime right away
        s_next_announce_ms = now;
    }
    if (r & KT_R_ALARM_STOP) {
        s_hushed = false;
        hal_audio_stop();
        hal_peer_announce(false);
    }
}

static bool is_ready_state(kt_state_t s)
{
    return s == KT_STATE_IDLE || s == KT_STATE_SETTING || s == KT_STATE_DISMISSED;
}

static void handle(kt_event_type_t type, int32_t arg, int64_t now)
{
    const kt_state_t before = s_timer.state;
    const unsigned result = kt_timer_event(&s_timer, type, arg, now);
    apply_result(result, now);
    if (s_timer.state == KT_STATE_RUNNING && (is_ready_state(before) || (result & KT_R_ALARM_STOP))) s_view.run_id++;
    if (s_timer.state == KT_STATE_PAUSED && before != KT_STATE_PAUSED) s_next_pause_remind_ms = now + APP_PAUSED_REMIND_EVERY_MS;
    if (type != KT_EV_TICK) cue_for(before, s_timer.state);  // only what a person did
}

int32_t app_ready_s(void)
{
    if (s_timer.state == KT_STATE_SETTING) return s_timer.set_s;
    return s_timer.last_s > 0 ? s_timer.last_s : KT_DEFAULT_DURATION_S;
}

// ---- Screen policy ----------------------------------------------------------------

typedef struct {
    bool on;
    int brightness;
    bool dock_face;
    bool wake_only;
} screen_t;

static screen_t screen_policy(int64_t now, bool vbus)
{
    const int64_t quiet = now - s_last_interaction_ms;
    switch (s_timer.state) {
    case KT_STATE_ALARMING: return (screen_t){true, 100, false, false};
    case KT_STATE_RUNNING: return (screen_t){true, quiet < APP_RUN_DIM_AFTER_MS ? 100 : 70, false, false};
    case KT_STATE_PAUSED:
        // A forgotten pause must not hold the screen on until the battery is flat. The
        // paused time is in flash, so the screen, and later the puck, can switch off.
        if (quiet >= APP_PAUSED_OFF_AFTER_MS) return (screen_t){false, 0, false, false};
        return (screen_t){true, quiet < APP_RUN_DIM_AFTER_MS ? 100 : 70, false, false};
    default: break;
    }
    if (s_settings_open) return (screen_t){true, 100, false, false};  // closes itself after 30 s
    screen_t sc;
    if (vbus) {
        if (quiet < APP_DOCK_FACE_AFTER_MS) sc = (screen_t){true, 100, false, false};
        else if (quiet < APP_DOCK_OFF_AFTER_MS) sc = (screen_t){true, 12, true, false};
        else sc = (screen_t){false, 0, true, false};
    } else {
        if (quiet < APP_IDLE_DIM_AFTER_MS) sc = (screen_t){true, 100, false, false};
        else if (quiet < APP_IDLE_OFF_AFTER_MS) sc = (screen_t){true, 35, false, false};
        else sc = (screen_t){false, 0, false, false};
    }
    // Another puck is done: light up to show which one. Nobody asked this puck for
    // anything, so it still counts as asleep: the first touch or press only wakes it.
    if (active_peer() && (!sc.on || sc.dock_face)) return (screen_t){true, 60, false, true};
    return sc;
}

static void apply_screen(const screen_t *sc)
{
    if (sc->on != s_display_on) {
        hal_display_set_on(sc->on);
        s_display_on = sc->on;
    }
    // Brighter at once (a touch, the alarm, a wake); dimmer gently, a step per tick, so
    // the dock face or the running dim settles in over about half a second instead of
    // the screen dropping in one frame.
    if (sc->on && sc->brightness != s_brightness) {
        int b = sc->brightness;
        if (s_brightness >= 0 && b < s_brightness) {
            const int step = (s_brightness - b) / 3;
            b = s_brightness - (step < 2 ? 2 : step);
            if (b < sc->brightness) b = sc->brightness;
        }
        hal_display_set_brightness(b);
        s_brightness = b;
    }
}

static const int8_t k_shift[8][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}};

static void build_view(int64_t now)
{
    s_view.state = s_timer.state;
    s_view.display_s = kt_timer_display_s(&s_timer, now);
    s_view.ready_s = app_ready_s();
    s_view.progress_pm = kt_timer_progress_permille(&s_timer, now);
    s_view.last_s = s_timer.last_s;
    s_view.overdue_s = (int32_t)(kt_timer_overdue_ms(&s_timer, now) / 1000);
    s_view.ready_valid = s_timer.state == KT_STATE_RUNNING && hal_time_valid();
    if (s_view.ready_valid) hal_local_hm(s_timer.end_ms, &s_view.ready_hour, &s_view.ready_min);
    const bool paused = s_timer.state == KT_STATE_PAUSED;
    s_view.paused_s = paused ? (int32_t)((now - s_timer.state_since_ms) / 1000) : 0;
    s_view.resume_valid = paused && hal_time_valid();
    if (s_view.resume_valid) hal_local_hm(now + s_timer.remaining_ms, &s_view.resume_hour, &s_view.resume_min);
    s_view.puck = hal_puck_config();
    s_view.clock_24h = s_set.clock_24h;
    s_view.settings_open = s_settings_open;
    s_view.save_failed = s_timer_dirty || s_settings_dirty;
    s_view.settings = s_set;
    s_view.update_open = s_update_open;
    hal_update_get(&s_view.update);
    s_view.time_valid = hal_time_valid();
    s_view.missed_valid = s_timer.missed_ms != 0 && is_ready_state(s_timer.state) && hal_time_valid();
    if (s_view.missed_valid) hal_local_hm(s_timer.missed_ms, &s_view.missed_hour, &s_view.missed_min);
    s_view.peer_id = active_peer();
    s_view.peer_accent = 0x888888;
    if (s_view.peer_id) {
        hal_peer_t info;
        if (hal_peer_get(s_view.peer_id, &info)) s_view.peer_accent = info.accent_rgb;
    }
    hal_power_get(&s_view.power);
    s_view.low_battery = !s_view.power.vbus && s_view.power.battery_pct >= 0 &&
                         s_view.power.battery_pct < APP_LOW_BATTERY_PCT;

    // Start the notice only after a sustained low reading. Evaluate it before the screen
    // policy is applied, so a sleeping puck can show the same three-second warning.
    const bool critical = s_view.power.valid && !s_view.power.vbus && (is_ready_state(s_timer.state) || paused) &&
                          s_view.power.battery_mv > 0 && s_view.power.battery_mv < APP_CRITICAL_BATTERY_MV;
    if (critical && !s_critical) s_critical_since = lv_tick_get();
    s_critical = critical;
    s_view.battery_empty = critical && lv_tick_get() - s_critical_since >= APP_CRITICAL_HOLD_MS;
    screen_t sc = screen_policy(now, s_view.power.vbus);
    // The brightness setting scales every level but the alarm's (and the empty notice below).
    if (sc.on && s_timer.state != KT_STATE_ALARMING && s_set.brightness < APP_BRIGHT_HIGH) {
        sc.brightness = LV_MAX(BRIGHT_MIN_PCT, sc.brightness * k_bright_pct[s_set.brightness] / 100);
    }
    if (s_view.battery_empty && !s_power_off_sent) {
        if (!sc.on) sc.wake_only = true;
        sc.on = true;
        sc.brightness = 100;
    }
    apply_screen(&sc);
    s_view.screen_off = !sc.on;
    s_view.dock_face = sc.dock_face && is_ready_state(s_timer.state);
    s_view.wake_only = sc.wake_only;

    // Burn-in: drift everything a little each minute, more on the long-lived dock face.
    // Never while someone is touching it, never during the alarm.
    const bool hold_still = now - s_last_interaction_ms < INTERACTION_ACTIVE_MS || s_timer.state == KT_STATE_ALARMING;
    const int amp = s_view.dock_face ? APP_DOCK_SHIFT_PX : 2;
    const int i = hold_still ? 0 : (int)((now / 60000) % 8);
    s_view.shift_x = k_shift[i][0] * amp;
    s_view.shift_y = k_shift[i][1] * amp;
}

static void interacted(int64_t now)
{
    s_last_interaction_ms = now;
    s_power_off_sent = false;
}

static void settings_save(void);

static bool update_busy(void)
{
    hal_update_status_t st;
    hal_update_get(&st);
    return st.phase == HAL_UPDATE_RECEIVING || st.phase == HAL_UPDATE_RESTARTING;
}

// Leave Settings (and the update page with it). False while an update is being written.
static bool close_settings(void)
{
    if (s_update_open) {
        if (update_busy()) return false;
        hal_update_stop();
        s_update_open = false;
    }
    s_settings_open = false;
    if (s_settings_dirty) settings_save();
    return true;
}

static void handle_input(const hal_input_t *in, int64_t now)
{
    const bool asleep = !s_display_on || s_view.dock_face || s_view.wake_only;
    // A queued physical press belongs to the state at detection. Never use an
    // old press to dismiss an alarm (or cancel a newer run) already shown.
    bool button = in->type == HAL_IN_PWR_SHORT || in->type == HAL_IN_PWR_LONG ||
                  in->type == HAL_IN_BOOT_SHORT || in->type == HAL_IN_BOOT_LONG;
    if (button && now < (s_timer.state == KT_STATE_ALARMING ? s_timer.alarm_start_ms : s_timer.state_since_ms)) return;
    if (s_settings_open) {
        // Any button closes settings; nothing else happens.
        if (in->type == HAL_IN_PWR_SHORT || in->type == HAL_IN_PWR_LONG || in->type == HAL_IN_BOOT_SHORT ||
            in->type == HAL_IN_BOOT_LONG) {
            close_settings();
            interacted(now);
            return;
        }
    }
    switch (in->type) {
    case HAL_IN_BOOT_LONG:
        if (!asleep && is_ready_state(s_timer.state)) s_settings_open = true;
        break;
    case HAL_IN_PEER: {
        const int id = abs((int)in->arg);
        if (id < 1 || id > 4 || id == hal_puck_config()->id) break;
        peer_t *p = &s_peer[id];
        if (in->arg > 0) {
            if (!p->active) {
                p->first_ms = now;
                p->next_chime_ms = now;
            }
            p->active = true;
            p->last_ms = now;
        } else {
            p->active = false;
        }
        break;
    }
    case HAL_IN_PWR_SHORT:
    case HAL_IN_BOOT_SHORT:
        if (asleep && s_timer.state != KT_STATE_ALARMING) break;  // first press only wakes
        if (in->type == HAL_IN_BOOT_SHORT &&
            (s_timer.state == KT_STATE_RUNNING || s_timer.state == KT_STATE_PAUSED || s_timer.state == KT_STATE_ALARMING)) {
            handle(KT_EV_ADD_TIME, 60, now);  // secondary button: +1 min
        } else if (s_timer.state == KT_STATE_IDLE || s_timer.state == KT_STATE_DISMISSED) {
            handle(KT_EV_START, app_ready_s(), now);  // the ready screen shows a time: start it
        } else {
            handle(KT_EV_BUTTON, 0, now);
        }
        break;
    case HAL_IN_PWR_LONG:
        if (!asleep || s_timer.state == KT_STATE_ALARMING) handle(KT_EV_BUTTON_LONG, 0, now);
        break;
    case HAL_IN_FACE_DOWN:
        if (s_set.flip_gesture) {
            if (s_timer.state == KT_STATE_ALARMING) handle(KT_EV_DISMISS, 0, now);
            else if (s_timer.state == KT_STATE_RUNNING) handle(KT_EV_PAUSE, 0, now);
        }
        break;
    case HAL_IN_TIME_JUMP: {
        const int64_t d = in->arg;
        kt_timer_t rebased = s_timer;
        kt_timer_time_jump(&rebased, d);
        kt_saved_t snap;
        kt_timer_save(&rebased, now + d, &snap);
        bool committed = hal_clock_hold(d) && hal_persist_save(PERSIST_KEY, &snap, sizeof snap);
        if (!hal_clock_finish(d, committed)) {
            save(hal_now_ms());  // Refresh the fallback in the unchanged epoch.
            break;
        }
        s_timer = rebased;
        s_timer_dirty = false;
        s_last_save_ms = now + d;
        s_last_interaction_ms += d;
        s_next_chime_ms += d;
        s_next_pause_remind_ms += d;
        s_next_announce_ms += d;
        for (int id = 1; id <= 4; id++) {
            s_peer[id].first_ms += d;
            s_peer[id].last_ms += d;
            s_peer[id].next_chime_ms += d;
        }
        break;
    }
    default: break;
    }
    switch (in->type) {
    case HAL_IN_PWR_SHORT:
    case HAL_IN_PWR_LONG:
    case HAL_IN_BOOT_SHORT:
    case HAL_IN_BOOT_LONG:
    case HAL_IN_MOTION:
    case HAL_IN_DOCKED:
    case HAL_IN_UNDOCKED:
    case HAL_IN_FACE_UP:
        interacted(now);
        if (asleep) {
            // Commit the wake before consuming another queued physical press.
            build_view(now);
        }
        break;
    default: break;
    }
}

static void process_inputs(void)
{
    hal_input_t in;
    while (hal_input_poll(&in)) {
        handle_input(&in, in.at_ms && in.type != HAL_IN_TIME_JUMP ? in.at_ms : hal_now_ms());
    }
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    process_inputs();  // deliver queued physical controls before periodic I/O
    hal_service();
    process_inputs();  // also consume events detected during service
    int64_t now = hal_now_ms();
    handle(KT_EV_TICK, 0, now);

    if (s_timer_dirty ? lv_tick_get() - s_timer_attempt >= SAVE_RETRY_MS :
        s_timer.state == KT_STATE_RUNNING && now - s_last_save_ms >= RUNNING_SAVE_EVERY_MS) save(now);
    if (s_settings_dirty && lv_tick_get() - s_settings_attempt >= SAVE_RETRY_MS) settings_save();
    run_alarm_sound(now);
    run_paused_reminder(now);
    run_peer_sound(now);
    if (s_timer.state == KT_STATE_ALARMING && now >= s_next_announce_ms) {
        hal_peer_announce(true);  // repeated so pucks that dock later still hear it
        s_next_announce_ms = now + ANNOUNCE_EVERY_MS;
    }
    const int64_t settings_for = s_update_open ? APP_UPDATE_CLOSE_AFTER_MS : APP_SETTINGS_CLOSE_AFTER_MS;
    if (s_update_open && update_busy()) interacted(now);  // an upload in progress is not idleness
    if (s_settings_open && (now - s_last_interaction_ms > settings_for || !is_ready_state(s_timer.state))) close_settings();

    const bool interacting = now - s_last_interaction_ms < INTERACTION_ACTIVE_MS;
    // The update page keeps the puck fully awake: light sleep would stall Wi-Fi and the upload.
    if (s_timer.state == KT_STATE_ALARMING || interacting || s_update_open) hal_set_activity(HAL_ACT_ACTIVE);
    else if (s_timer.state == KT_STATE_RUNNING) hal_set_activity(HAL_ACT_RUNNING);
    else hal_set_activity(HAL_ACT_IDLE);

    build_view(now);

    // Idle off the dock for a long time, or the battery is nearly empty and nothing is
    // running: switch the whole puck off. A PWR press or the dock brings it back; the RTC
    // keeps time meanwhile. A running or alarming timer is never cut off. A paused one may
    // be: its remaining time is saved and comes back paused.
    // "Nearly empty" has to hold for a few seconds: one low reading under load (a chime,
    // a radio burst) is not it. Then the screen says so for a moment before going dark.
    const bool may_power_off = (is_ready_state(s_timer.state) || s_timer.state == KT_STATE_PAUSED) && s_view.power.valid && !s_view.power.vbus;
    const uint32_t low_for = s_critical ? lv_tick_get() - s_critical_since : 0;
    if (may_power_off && !s_power_off_sent &&
        ((!s_timer_dirty && !s_settings_dirty && now - s_last_interaction_ms >= APP_POWER_OFF_AFTER_MS) || low_for >= APP_CRITICAL_HOLD_MS + APP_CRITICAL_NOTICE_MS)) {
        s_power_off_sent = hal_power_off();
    }

    // Nothing to draw while the screen is off: run the controller at 4 Hz.
    lv_timer_set_period(s_tick, s_view.screen_off ? 250 : TICK_MS);

    ui_update(&s_view);
}

// ---- Settings ---------------------------------------------------------------------

static void settings_apply(void)
{
    hal_set_auto_rotate(s_set.auto_rotate);
    hal_peer_listen(s_set.peers);
}

static void quick_sort(void)
{
    for (int i = 1; i < APP_QUICK_COUNT; i++) {
        for (int j = i; j > 0 && s_quick.min[j - 1] > s_quick.min[j]; j--) {
            const uint8_t t = s_quick.min[j];
            s_quick.min[j] = s_quick.min[j - 1];
            s_quick.min[j - 1] = t;
        }
    }
}

static void quick_defaults(void)
{
    memset(&s_quick, 0, sizeof s_quick);
    s_quick.version = QUICK_VERSION;
    memcpy(s_quick.min, k_quick_default, sizeof s_quick.min);
}

static void settings_load(void)
{
    const hal_puck_config_t *cfg = hal_puck_config();
    const app_settings_t defaults = {
        .version = SETTINGS_VERSION,
        .clock_24h = cfg->clock_24h,
        .flip_gesture = cfg->flip_gesture,
        .volume = APP_VOL_NORMAL,
        .auto_rotate = cfg->auto_rotate,
        .peers = 1,
        .brightness = APP_BRIGHT_HIGH,
    };
    app_settings_t saved;
    const bool loaded = hal_persist_load(SETTINGS_KEY, &saved, sizeof saved) && saved.volume <= APP_VOL_LOUD;
    if (loaded && saved.version == 1) {
        // Version 1 had no brightness (the byte was reserved, zero): keep the rest, full brightness.
        s_set = saved;
        s_set.version = SETTINGS_VERSION;
        s_set.brightness = APP_BRIGHT_HIGH;
    } else if (loaded && saved.version == SETTINGS_VERSION && saved.brightness <= APP_BRIGHT_HIGH) {
        s_set = saved;
    } else {
        s_set = defaults;
    }

    quick_t q;
    bool ok = hal_persist_load(QUICK_KEY, &q, sizeof q) && q.version == QUICK_VERSION;
    for (int i = 0; ok && i < APP_QUICK_COUNT; i++) ok = q.min[i] >= 1 && q.min[i] <= APP_QUICK_MAX_MIN;
    if (ok) {
        s_quick = q;
        quick_sort();
    } else {
        quick_defaults();
    }
    settings_apply();
}

// Settings and QUICK SET times are saved together: one retry and one "not saved" state.
static void settings_save(void)
{
    s_settings_attempt = lv_tick_get();
    const bool set_ok = hal_persist_save(SETTINGS_KEY, &s_set, sizeof s_set);
    const bool quick_ok = hal_persist_save(QUICK_KEY, &s_quick, sizeof s_quick);
    s_settings_dirty = !(set_ok && quick_ok);
}

void app_settings_open(void)
{
    if (!is_ready_state(s_timer.state)) return;
    s_settings_open = true;
    app_wake();
}

void app_settings_close(void)
{
    close_settings();
    app_wake();
}

void app_update_open(void)
{
    if (!s_settings_open) return;
    s_update_open = true;
    hal_update_start();  // on failure the status says why; the page shows it
    app_wake();
}

void app_update_close(void)
{
    if (s_update_open && update_busy()) return;
    hal_update_stop();
    s_update_open = false;
    app_wake();
}

void app_settings_cycle(app_setting_t which)
{
    switch (which) {
    case APP_SET_CLOCK_24H: s_set.clock_24h = !s_set.clock_24h; break;
    case APP_SET_FLIP: s_set.flip_gesture = !s_set.flip_gesture; break;
    case APP_SET_AUTO_ROTATE: s_set.auto_rotate = !s_set.auto_rotate; break;
    case APP_SET_PEERS: s_set.peers = !s_set.peers; break;
    case APP_SET_BRIGHTNESS: s_set.brightness = (uint8_t)((s_set.brightness + 1) % 3); break;  // shows at once
    case APP_SET_VOLUME:
        s_set.volume = (uint8_t)((s_set.volume + 1) % 3);
        play_chime(75, 1);  // preview at a typical alarm level
        break;
    default: return;
    }
    settings_apply();
    settings_save();
    app_wake();
}

const char *app_setting_label(app_setting_t which)
{
    switch (which) {
    case APP_SET_VOLUME: return "ALARM VOLUME";
    case APP_SET_BRIGHTNESS: return "BRIGHTNESS";
    case APP_SET_QUICK: return "QUICK SET TIMES";
    case APP_SET_CLOCK_24H: return "24-HOUR CLOCK";
    case APP_SET_FLIP: return "FLIP TO PAUSE";
    case APP_SET_AUTO_ROTATE: return "ROTATE SCREEN";
    case APP_SET_PEERS: return "HEAR OTHER PUCKS";
    case APP_SET_UPDATE: return "FIRMWARE UPDATE";
    default: return "";
    }
}

const char *app_setting_value(app_setting_t which)
{
    static const char *vol[3] = {"SOFT", "NORMAL", "LOUD"};
    static const char *bright[3] = {"LOW", "MEDIUM", "HIGH"};
    switch (which) {
    case APP_SET_BRIGHTNESS: return bright[s_set.brightness < 3 ? s_set.brightness : 2];
    case APP_SET_QUICK:
    case APP_SET_UPDATE: return LV_SYMBOL_RIGHT;
    case APP_SET_CLOCK_24H: return s_set.clock_24h ? "ON" : "OFF";
    case APP_SET_FLIP: return s_set.flip_gesture ? "ON" : "OFF";
    case APP_SET_AUTO_ROTATE: return s_set.auto_rotate ? "ON" : "OFF";
    case APP_SET_PEERS: return s_set.peers ? "ON" : "OFF";
    case APP_SET_VOLUME: return vol[s_set.volume < 3 ? s_set.volume : 1];
    default: return "";
    }
}

// ---- Public -----------------------------------------------------------------------

void app_init(void)
{
    const int64_t now = hal_now_ms();
    memset(&s_view, 0, sizeof s_view);
    s_timer_dirty = s_settings_dirty = false;
    kt_saved_t snap;
    bool loaded = hal_persist_load(PERSIST_KEY, &snap, sizeof snap);
    // Earlier firmware saved unprovisioned clocks near 1970 without marking
    // their epoch. The board accepts RTC dates from 2025 onward.
    bool trusted = loaded && hal_time_valid() && snap.saved_at_ms >= 1735689600000LL;
    if (!loaded || !kt_timer_restore(&s_timer, &snap, now, trusted)) {
        kt_timer_init(&s_timer, 0, now);
    }
    // Once fallback recovery has paused a run, persist that decision even if
    // the clock becomes valid again before the user resumes it.
    if (s_timer.state == KT_STATE_PAUSED && snap.state == KT_STATE_RUNNING) save(now);
    if (s_timer.state == KT_STATE_ALARMING) s_next_chime_ms = s_next_announce_ms = now;
    s_next_pause_remind_ms = now + APP_PAUSED_REMIND_EVERY_MS;
    s_last_save_ms = now;
    s_settings_open = false;
    s_update_open = false;
    s_critical = false;
    s_hushed = false;
    memset(s_peer, 0, sizeof s_peer);
    settings_load();
    interacted(now);
    s_brightness = -1;
    s_display_on = true;
    hal_display_set_on(true);

    build_view(now);
    ui_create(&s_view);
    s_tick = lv_timer_create(tick_cb, TICK_MS, NULL);
}

void app_deinit(void)
{
    if (s_tick) lv_timer_delete(s_tick);
    s_tick = NULL;
    hal_audio_stop();
    ui_destroy();
}

static void refresh(int64_t now)
{
    build_view(now);
    ui_update(&s_view);
}

void app_send(kt_event_type_t type, int32_t arg)
{
    const int64_t now = hal_now_ms();
    interacted(now);
    handle(type, arg, now);
    refresh(now);
}

void app_wake(void)
{
    const int64_t now = hal_now_ms();
    interacted(now);
    refresh(now);
}

void app_touch(void)
{
    interacted(hal_now_ms());
}

void app_picker_touch(void)
{
    const int64_t now = hal_now_ms();
    interacted(now);
    if (s_timer.state != KT_STATE_ALARMING) return;
    if (!s_hushed) hal_audio_stop();
    s_hushed = true;
    s_hush_since = lv_tick_get();
}

void app_picker_done(void)
{
    if (!s_hushed) return;
    s_hushed = false;
    s_next_chime_ms = hal_now_ms();  // still ringing: straight back to it
}

void app_start_ready(void)
{
    app_send(KT_EV_START, app_ready_s());
}

const kt_timer_t *app_timer(void)
{
    return &s_timer;
}

// ---- QUICK SET times --------------------------------------------------------------

int app_quick_min(int index)
{
    return index >= 0 && index < APP_QUICK_COUNT ? s_quick.min[index] : 0;
}

int app_quick_set(int index, int minutes)
{
    if (index < 0 || index >= APP_QUICK_COUNT) return index;
    s_quick.min[index] = (uint8_t)LV_CLAMP(1, minutes, APP_QUICK_MAX_MIN);
    // Bubble the changed tile into place; equal times stay where they are.
    int i = index;
    while (i > 0 && s_quick.min[i - 1] > s_quick.min[i]) {
        const uint8_t t = s_quick.min[i - 1];
        s_quick.min[i - 1] = s_quick.min[i];
        s_quick.min[i] = t;
        i--;
    }
    while (i < APP_QUICK_COUNT - 1 && s_quick.min[i + 1] < s_quick.min[i]) {
        const uint8_t t = s_quick.min[i + 1];
        s_quick.min[i + 1] = s_quick.min[i];
        s_quick.min[i] = t;
        i++;
    }
    settings_save();
    app_wake();
    return i;
}

void app_quick_reset(void)
{
    quick_defaults();
    settings_save();
    app_wake();
}
