#include "app.h"

#include <string.h>

#include "kt/alarm.h"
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
static int64_t s_last_interaction_ms;
static int64_t s_next_chime_ms;
static int s_brightness = -1;
static bool s_display_on = true;
static bool s_power_off_sent;

// ---- Chimes -------------------------------------------------------------------------
// One recognisable pattern per puck (by ear: "which one is going off?"). Placeholder
// tunes; Phase 4 polishes them.

#define C6 1047
#define E6 1319
#define G6 1568
#define A6 1760
#define C7 2093

typedef struct {
    hal_note_t notes[8];
    size_t count;
} chime_t;

static const chime_t k_chimes[] = {
    {{{C6, 180}, {0, 50}, {E6, 180}, {0, 50}, {G6, 400}}, 5},   // rising
    {{{G6, 260}, {0, 80}, {E6, 500}}, 3},                        // ding-dong
    {{{G6, 180}, {0, 50}, {E6, 180}, {0, 50}, {C6, 400}}, 5},   // falling
    {{{A6, 120}, {0, 60}, {A6, 120}, {0, 60}, {C7, 400}}, 5},   // knock-knock-ding
};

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

static void play_chime(int volume, int repeats)
{
    const hal_puck_config_t *cfg = hal_puck_config();
    const chime_t *c = &k_chimes[cfg->chime % (sizeof k_chimes / sizeof k_chimes[0])];
    hal_note_t buf[16];
    size_t n = 0;
    for (int r = 0; r < repeats; r++) {
        for (size_t i = 0; i < c->count && n < 16; i++) buf[n++] = c->notes[i];
    }
    hal_audio_play(buf, n, volume);
}

static void run_alarm_sound(int64_t now)
{
    if (s_timer.state != KT_STATE_ALARMING) return;
    const alarm_step_t step = alarm_step(kt_alarm_level(kt_timer_overdue_ms(&s_timer, now)));
    if (step.period_ms == 0 || now < s_next_chime_ms) return;
    play_chime(step.volume, step.repeats);
    s_next_chime_ms = now + step.period_ms;
}

// ---- Core plumbing ----------------------------------------------------------------

static void save(int64_t now)
{
    kt_saved_t snap;
    kt_timer_save(&s_timer, now, &snap);
    hal_persist_save(PERSIST_KEY, &snap, sizeof snap);
    s_last_save_ms = now;
}

static void apply_result(unsigned r, int64_t now)
{
    if (r & KT_R_PERSIST) save(now);
    if (r & KT_R_ALARM_START) s_next_chime_ms = now;  // first chime right away
    if (r & KT_R_ALARM_STOP) hal_audio_stop();
}

static void handle(kt_event_type_t type, int32_t arg, int64_t now)
{
    apply_result(kt_timer_event(&s_timer, type, arg, now), now);
}

static bool is_ready_state(kt_state_t s)
{
    return s == KT_STATE_IDLE || s == KT_STATE_SETTING || s == KT_STATE_DISMISSED;
}

int32_t app_ready_s(void)
{
    if (s_timer.state == KT_STATE_SETTING) return s_timer.set_s;
    return s_timer.last_s > 0 ? s_timer.last_s : APP_DEFAULT_READY_S;
}

// ---- Screen policy ----------------------------------------------------------------

typedef struct {
    bool on;
    int brightness;
    bool dock_face;
} screen_t;

static screen_t screen_policy(int64_t now, bool vbus)
{
    const int64_t quiet = now - s_last_interaction_ms;
    switch (s_timer.state) {
    case KT_STATE_ALARMING: return (screen_t){true, 100, false};
    case KT_STATE_RUNNING:
    case KT_STATE_PAUSED: return (screen_t){true, quiet < APP_RUN_DIM_AFTER_MS ? 100 : 70, false};
    default: break;
    }
    if (vbus) {
        if (quiet < APP_DOCK_FACE_AFTER_MS) return (screen_t){true, 100, false};
        if (quiet < APP_DOCK_OFF_AFTER_MS) return (screen_t){true, 12, true};
        return (screen_t){false, 0, true};
    }
    if (quiet < APP_IDLE_DIM_AFTER_MS) return (screen_t){true, 100, false};
    if (quiet < APP_IDLE_OFF_AFTER_MS) return (screen_t){true, 35, false};
    return (screen_t){false, 0, false};
}

static void apply_screen(const screen_t *sc)
{
    if (sc->on != s_display_on) {
        hal_display_set_on(sc->on);
        s_display_on = sc->on;
    }
    if (sc->on && sc->brightness != s_brightness) {
        hal_display_set_brightness(sc->brightness);
        s_brightness = sc->brightness;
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
    s_view.puck = hal_puck_config();
    s_view.clock_24h = s_view.puck->clock_24h;
    hal_power_get(&s_view.power);
    s_view.low_battery = !s_view.power.vbus && s_view.power.battery_pct >= 0 &&
                         s_view.power.battery_pct < APP_LOW_BATTERY_PCT;

    const screen_t sc = screen_policy(now, s_view.power.vbus);
    apply_screen(&sc);
    s_view.screen_off = !sc.on;
    s_view.dock_face = sc.dock_face && is_ready_state(s_timer.state);

    // Burn-in: drift everything a little each minute, more on the long-lived dock face.
    // Never while someone is touching it, never during the alarm.
    const bool hold_still = now - s_last_interaction_ms < INTERACTION_ACTIVE_MS || s_timer.state == KT_STATE_ALARMING;
    const int amp = s_view.dock_face ? 6 : 2;
    const int i = hold_still ? 0 : (int)((now / 60000) % 8);
    s_view.shift_x = k_shift[i][0] * amp;
    s_view.shift_y = k_shift[i][1] * amp;
}

static void interacted(int64_t now)
{
    s_last_interaction_ms = now;
    s_power_off_sent = false;
}

static void handle_input(const hal_input_t *in, int64_t now)
{
    const bool asleep = !s_display_on || s_view.dock_face;
    switch (in->type) {
    case HAL_IN_PWR_SHORT:
    case HAL_IN_BOOT_SHORT:
        if (asleep && s_timer.state != KT_STATE_ALARMING) break;  // first press only wakes
        if (in->type == HAL_IN_BOOT_SHORT &&
            (s_timer.state == KT_STATE_RUNNING || s_timer.state == KT_STATE_PAUSED || s_timer.state == KT_STATE_ALARMING)) {
            handle(KT_EV_ADD_TIME, 60, now);  // secondary button: +1 min
        } else if (s_timer.state == KT_STATE_IDLE) {
            handle(KT_EV_START, app_ready_s(), now);  // the ready screen shows a time: start it
        } else {
            handle(KT_EV_BUTTON, 0, now);
        }
        break;
    case HAL_IN_PWR_LONG:
        if (!asleep || s_timer.state == KT_STATE_ALARMING) handle(KT_EV_BUTTON_LONG, 0, now);
        break;
    case HAL_IN_FACE_DOWN:
        if (hal_puck_config()->flip_gesture) {
            if (s_timer.state == KT_STATE_ALARMING) handle(KT_EV_DISMISS, 0, now);
            else if (s_timer.state == KT_STATE_RUNNING) handle(KT_EV_PAUSE, 0, now);
        }
        break;
    case HAL_IN_TIME_JUMP:
        // Clock corrected (SNTP): shift stored end times so remaining time stays put.
        kt_timer_time_jump(&s_timer, (int64_t)in->arg * 1000);
        s_last_interaction_ms += (int64_t)in->arg * 1000;
        s_next_chime_ms += (int64_t)in->arg * 1000;
        save(hal_now_ms());  // the clock has already been stepped
        break;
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
    case HAL_IN_FACE_UP: interacted(now); break;
    default: break;
    }
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    int64_t now = hal_now_ms();

    hal_input_t in;
    while (hal_input_poll(&in)) handle_input(&in, now);
    now = hal_now_ms();  // a clock correction may have just been applied
    handle(KT_EV_TICK, 0, now);

    if (s_timer.state == KT_STATE_RUNNING && now - s_last_save_ms >= RUNNING_SAVE_EVERY_MS) save(now);
    run_alarm_sound(now);

    const bool interacting = now - s_last_interaction_ms < INTERACTION_ACTIVE_MS;
    if (s_timer.state == KT_STATE_ALARMING || interacting) hal_set_activity(HAL_ACT_ACTIVE);
    else if (s_timer.state == KT_STATE_RUNNING) hal_set_activity(HAL_ACT_RUNNING);
    else hal_set_activity(HAL_ACT_IDLE);

    build_view(now);

    // Idle off the dock for a long time, or the battery is nearly empty and nothing is
    // running: switch the whole puck off. A PWR press or the dock brings it back; the RTC
    // keeps time meanwhile. A running timer is never cut off.
    const bool critical = s_view.power.battery_mv > 0 && s_view.power.battery_mv < APP_CRITICAL_BATTERY_MV;
    if (is_ready_state(s_timer.state) && !s_view.power.vbus && !s_power_off_sent &&
        (now - s_last_interaction_ms >= APP_POWER_OFF_AFTER_MS || critical)) {
        s_power_off_sent = true;
        hal_power_off();
    }

    // Nothing to draw while the screen is off: run the controller at 4 Hz.
    lv_timer_set_period(s_tick, s_view.screen_off ? 250 : TICK_MS);

    ui_update(&s_view);
}

// ---- Public -----------------------------------------------------------------------

void app_init(void)
{
    const int64_t now = hal_now_ms();
    kt_saved_t snap;
    if (!hal_persist_load(PERSIST_KEY, &snap, sizeof snap) ||
        !kt_timer_restore(&s_timer, &snap, now, hal_time_valid())) {
        kt_timer_init(&s_timer, 0, now);
    }
    if (s_timer.state == KT_STATE_ALARMING) s_next_chime_ms = now;
    s_last_save_ms = now;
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

void app_start_ready(void)
{
    app_send(KT_EV_START, app_ready_s());
}

const kt_timer_t *app_timer(void)
{
    return &s_timer;
}
