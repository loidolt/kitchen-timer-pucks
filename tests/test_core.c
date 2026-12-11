#include "kt/alarm.h"
#include "kt/button.h"
#include "kt/chime.h"
#include "kt/format.h"
#include "kt/timer.h"
#include "kt_test.h"

int kt_test_failures = 0;
int kt_test_checks = 0;

// 2026-12-24 18:00:00 UTC, in ms.
static const int64_t T0 = 1798135200000LL;
#define S(x) ((int64_t)(x) * 1000)
#define MIN(x) S((x) * 60)

static unsigned ev(kt_timer_t *t, kt_event_type_t type, int32_t arg, int64_t now)
{
    return kt_timer_event(t, type, arg, now);
}

// ---- State machine ----------------------------------------------------------------

static void test_init_is_idle(void)
{
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    CHECK_EQ(t.state, KT_STATE_IDLE);
    CHECK_EQ(kt_timer_remaining_ms(&t, T0), 0);
    CHECK_EQ(kt_timer_progress_permille(&t, T0), 0);
}

static void test_button_only_flow(void)
{
    // Set -> run -> pause -> resume -> alarm -> dismiss -> idle, button alone.
    kt_timer_t t;
    kt_timer_init(&t, 180, T0);

    ev(&t, KT_EV_BUTTON, 0, T0);  // idle -> setting, preloaded with last
    CHECK_EQ(t.state, KT_STATE_SETTING);
    CHECK_EQ(t.set_s, 180);

    unsigned r = ev(&t, KT_EV_BUTTON, 0, T0 + S(1));  // start
    CHECK_EQ(t.state, KT_STATE_RUNNING);
    CHECK(r & KT_R_PERSIST);
    CHECK_EQ(kt_timer_remaining_ms(&t, T0 + S(1)), S(180));

    ev(&t, KT_EV_BUTTON, 0, T0 + S(61));  // pause after 60 s
    CHECK_EQ(t.state, KT_STATE_PAUSED);
    CHECK_EQ(kt_timer_remaining_ms(&t, T0 + S(500)), S(120));  // frozen

    ev(&t, KT_EV_BUTTON, 0, T0 + S(1000));  // resume much later
    CHECK_EQ(t.state, KT_STATE_RUNNING);
    CHECK_EQ(kt_timer_remaining_ms(&t, T0 + S(1000)), S(120));

    r = ev(&t, KT_EV_TICK, 0, T0 + S(1119));
    CHECK_EQ(t.state, KT_STATE_RUNNING);
    CHECK_EQ(kt_timer_display_s(&t, T0 + S(1119)), 1);

    r = ev(&t, KT_EV_TICK, 0, T0 + S(1120));
    CHECK_EQ(t.state, KT_STATE_ALARMING);
    CHECK(r & KT_R_ALARM_START);
    CHECK(r & KT_R_PERSIST);

    r = ev(&t, KT_EV_BUTTON, 0, T0 + S(1130));
    CHECK_EQ(t.state, KT_STATE_DISMISSED);
    CHECK(r & KT_R_ALARM_STOP);

    ev(&t, KT_EV_TICK, 0, T0 + S(1130) + KT_DISMISSED_TIMEOUT_MS - 1);
    CHECK_EQ(t.state, KT_STATE_DISMISSED);
    ev(&t, KT_EV_TICK, 0, T0 + S(1130) + KT_DISMISSED_TIMEOUT_MS);
    CHECK_EQ(t.state, KT_STATE_IDLE);
    CHECK_EQ(t.last_s, 180);
}

static void test_setting_default_and_edit(void)
{
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_EDIT, 0, T0);
    CHECK_EQ(t.state, KT_STATE_SETTING);
    CHECK_EQ(t.set_s, 300);  // default 5 min with no history

    ev(&t, KT_EV_SET_DURATION, 600, T0);
    CHECK_EQ(t.set_s, 600);
    ev(&t, KT_EV_ADJUST, -30, T0);
    CHECK_EQ(t.set_s, 570);
    ev(&t, KT_EV_ADJUST, -100000, T0);
    CHECK_EQ(t.set_s, 0);

    unsigned r = ev(&t, KT_EV_BUTTON, 0, T0);  // can't start zero
    CHECK(r & KT_R_IGNORED);
    CHECK_EQ(t.state, KT_STATE_SETTING);

    ev(&t, KT_EV_SET_DURATION, 999999, T0);
    CHECK_EQ(t.set_s, KT_MAX_DURATION_S);
}

static void test_setting_timeout_resets_on_edit(void)
{
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_EDIT, 0, T0);
    ev(&t, KT_EV_ADJUST, 10, T0 + KT_SETTING_TIMEOUT_MS - 1000);  // touching refreshes
    ev(&t, KT_EV_TICK, 0, T0 + KT_SETTING_TIMEOUT_MS + 1000);
    CHECK_EQ(t.state, KT_STATE_SETTING);
    ev(&t, KT_EV_TICK, 0, T0 + 2 * KT_SETTING_TIMEOUT_MS);
    CHECK_EQ(t.state, KT_STATE_IDLE);
}

static void test_presets_start_directly(void)
{
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 600, T0);  // preset chip from idle
    CHECK_EQ(t.state, KT_STATE_RUNNING);
    CHECK_EQ(t.last_s, 600);

    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_EDIT, 0, T0);
    ev(&t, KT_EV_START, 60, T0);  // preset chip from setter overrides dial
    CHECK_EQ(kt_timer_remaining_ms(&t, T0), S(60));

    kt_timer_init(&t, 0, T0);
    unsigned r = ev(&t, KT_EV_START, 0, T0);
    CHECK(r & KT_R_IGNORED);
    CHECK_EQ(t.state, KT_STATE_IDLE);
}

static void test_repeat_last(void)
{
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    unsigned r = ev(&t, KT_EV_REPEAT_LAST, 0, T0);
    CHECK(r & KT_R_IGNORED);  // nothing to repeat

    kt_timer_init(&t, 420, T0);
    ev(&t, KT_EV_REPEAT_LAST, 0, T0);
    CHECK_EQ(t.state, KT_STATE_RUNNING);
    CHECK_EQ(kt_timer_remaining_ms(&t, T0), S(420));
}

static void test_add_time_running_and_paused(void)
{
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 60, T0);
    ev(&t, KT_EV_ADD_TIME, 60, T0 + S(30));
    CHECK_EQ(kt_timer_remaining_ms(&t, T0 + S(30)), S(90));
    CHECK_EQ(t.total_ms, S(120));
    CHECK_EQ(t.last_s, 60);  // adding time doesn't change "repeat last"

    ev(&t, KT_EV_PAUSE, 0, T0 + S(40));
    ev(&t, KT_EV_ADD_TIME, 300, T0 + S(50));
    CHECK_EQ(kt_timer_remaining_ms(&t, T0 + S(50)), S(380));
    CHECK_EQ(t.total_ms, S(420));

    unsigned r = ev(&t, KT_EV_ADD_TIME, -5, T0 + S(50));
    CHECK(r & KT_R_IGNORED);
}

static void test_add_time_is_capped(void)
{
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, KT_MAX_DURATION_S - 10, T0);
    ev(&t, KT_EV_ADD_TIME, 300, T0);
    CHECK_EQ(kt_timer_remaining_ms(&t, T0), S(KT_MAX_DURATION_S));
}

static void test_snooze_from_alarm(void)
{
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 600, T0);
    ev(&t, KT_EV_TICK, 0, T0 + S(600));
    CHECK_EQ(t.state, KT_STATE_ALARMING);

    unsigned r = ev(&t, KT_EV_ADD_TIME, 60, T0 + S(610));  // "+1 min"
    CHECK_EQ(t.state, KT_STATE_RUNNING);
    CHECK(r & KT_R_ALARM_STOP);
    CHECK_EQ(kt_timer_remaining_ms(&t, T0 + S(610)), S(60));
    CHECK_EQ(t.last_s, 600);  // snooze keeps the original for "repeat last"
    CHECK_EQ(kt_timer_progress_permille(&t, T0 + S(640)), 500);
}

static void test_expiry_detected_on_any_event(void)
{
    // A button press that arrives after the end (no tick in between, e.g. after a long
    // light sleep) must see the alarm first, then act on it.
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 60, T0);
    unsigned r = ev(&t, KT_EV_BUTTON, 0, T0 + S(65));
    CHECK(r & KT_R_ALARM_START);
    CHECK(r & KT_R_ALARM_STOP);
    CHECK_EQ(t.state, KT_STATE_DISMISSED);
    CHECK_EQ(t.alarm_start_ms, T0 + S(60));
}

static void test_long_press_cancels(void)
{
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 60, T0);
    ev(&t, KT_EV_BUTTON_LONG, 0, T0 + S(5));
    CHECK_EQ(t.state, KT_STATE_IDLE);

    ev(&t, KT_EV_START, 60, T0);
    ev(&t, KT_EV_PAUSE, 0, T0 + S(5));
    ev(&t, KT_EV_BUTTON_LONG, 0, T0 + S(6));
    CHECK_EQ(t.state, KT_STATE_IDLE);

    ev(&t, KT_EV_START, 60, T0);
    ev(&t, KT_EV_TICK, 0, T0 + S(60));
    unsigned r = ev(&t, KT_EV_BUTTON_LONG, 0, T0 + S(61));  // long press also dismisses
    CHECK_EQ(t.state, KT_STATE_DISMISSED);
    CHECK(r & KT_R_ALARM_STOP);
}

static void test_invalid_events_are_flagged(void)
{
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    CHECK(ev(&t, KT_EV_PAUSE, 0, T0) & KT_R_IGNORED);
    CHECK(ev(&t, KT_EV_DISMISS, 0, T0) & KT_R_IGNORED);
    CHECK(ev(&t, KT_EV_ADJUST, 10, T0) & KT_R_IGNORED);
    CHECK_EQ(ev(&t, KT_EV_TICK, 0, T0), KT_R_NONE);
    ev(&t, KT_EV_START, 60, T0);
    CHECK(ev(&t, KT_EV_RESUME, 0, T0) & KT_R_IGNORED);
    CHECK(ev(&t, KT_EV_SET_DURATION, 5, T0) & KT_R_IGNORED);
    CHECK_EQ(kt_timer_remaining_ms(&t, T0), S(60));
}

static void test_unattended_alarm_gives_up(void)
{
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 60, T0);
    ev(&t, KT_EV_TICK, 0, T0 + S(60));
    CHECK_EQ(t.state, KT_STATE_ALARMING);

    unsigned r = ev(&t, KT_EV_TICK, 0, T0 + S(60) + KT_ALARM_GIVE_UP_MS - 1);
    CHECK_EQ(t.state, KT_STATE_ALARMING);
    CHECK_EQ(r, KT_R_NONE);

    r = ev(&t, KT_EV_TICK, 0, T0 + S(60) + KT_ALARM_GIVE_UP_MS);
    CHECK_EQ(t.state, KT_STATE_IDLE);
    CHECK(r & KT_R_ALARM_STOP);
    CHECK(r & KT_R_PERSIST);
    CHECK_EQ(t.last_s, 60);  // "repeat last" survives
    CHECK_EQ(t.missed_ms, T0 + S(60));  // and the puck remembers when it rang
    // The give-up point is where the escalation schedule goes silent.
    CHECK_EQ(kt_alarm_level(KT_ALARM_GIVE_UP_MS), KT_ALARM_SILENT);
    CHECK(kt_alarm_level(KT_ALARM_GIVE_UP_MS - 1) != KT_ALARM_SILENT);

    // Found long after the end (battery was flat for a day): alarming for one tick so
    // the app can react, then idle.
    kt_timer_t back;
    kt_saved_t s;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 60, T0);
    kt_timer_save(&t, T0, &s);
    CHECK(kt_timer_restore(&back, &s, T0 + S(86400), true));
    CHECK_EQ(back.state, KT_STATE_ALARMING);
    r = ev(&back, KT_EV_TICK, 0, T0 + S(86400));
    CHECK_EQ(back.state, KT_STATE_IDLE);
    CHECK(r & KT_R_ALARM_STOP);
    CHECK_EQ(back.missed_ms, T0 + S(60));
}

static void test_missed_alarm_mark(void)
{
    kt_timer_t t, back;
    kt_saved_t s;
    kt_timer_init(&t, 0, T0);
    CHECK_EQ(t.missed_ms, 0);
    CHECK(ev(&t, KT_EV_BUTTON_LONG, 0, T0) & KT_R_IGNORED);  // nothing to clear

    ev(&t, KT_EV_START, 60, T0);
    ev(&t, KT_EV_TICK, 0, T0 + S(60));
    ev(&t, KT_EV_TICK, 0, T0 + S(60) + KT_ALARM_GIVE_UP_MS);
    CHECK_EQ(t.missed_ms, T0 + S(60));

    // Survives power-off, follows a clock correction, is dropped if the clock was lost.
    kt_timer_save(&t, T0 + S(4000), &s);
    CHECK(kt_timer_restore(&back, &s, T0 + S(5000), true));
    CHECK_EQ(back.state, KT_STATE_IDLE);
    CHECK_EQ(back.missed_ms, T0 + S(60));
    kt_timer_time_jump(&back, S(30));
    CHECK_EQ(back.missed_ms, T0 + S(90));
    CHECK(kt_timer_restore(&back, &s, T0 + S(5000), false));
    CHECK_EQ(back.missed_ms, 0);

    // Setting a time keeps it; a long press clears it; so does the next start.
    ev(&t, KT_EV_EDIT, 0, T0 + S(5000));
    ev(&t, KT_EV_CANCEL, 0, T0 + S(5001));
    CHECK_EQ(t.missed_ms, T0 + S(60));
    unsigned r = ev(&t, KT_EV_BUTTON_LONG, 0, T0 + S(5002));
    CHECK_EQ(t.missed_ms, 0);
    CHECK(r & KT_R_PERSIST);

    ev(&t, KT_EV_START, 60, T0 + S(6000));
    ev(&t, KT_EV_TICK, 0, T0 + S(6060) + KT_ALARM_GIVE_UP_MS);  // alarming
    ev(&t, KT_EV_TICK, 0, T0 + S(6060) + KT_ALARM_GIVE_UP_MS);  // gave up
    CHECK_EQ(t.missed_ms, T0 + S(6060));
    ev(&t, KT_EV_START, 60, T0 + S(20000));
    CHECK_EQ(t.missed_ms, 0);

    // An alarm that was answered leaves no mark.
    ev(&t, KT_EV_TICK, 0, T0 + S(20060));
    ev(&t, KT_EV_DISMISS, 0, T0 + S(20070));
    ev(&t, KT_EV_TICK, 0, T0 + S(20070) + KT_DISMISSED_TIMEOUT_MS);
    CHECK_EQ(t.state, KT_STATE_IDLE);
    CHECK_EQ(t.missed_ms, 0);
}

// ---- Time math --------------------------------------------------------------------

static void test_display_rounds_up(void)
{
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 10, T0);
    CHECK_EQ(kt_timer_display_s(&t, T0), 10);
    CHECK_EQ(kt_timer_display_s(&t, T0 + 1), 10);
    CHECK_EQ(kt_timer_display_s(&t, T0 + 999), 10);
    CHECK_EQ(kt_timer_display_s(&t, T0 + 1000), 9);
    CHECK_EQ(kt_timer_display_s(&t, T0 + 9999), 1);
    CHECK_EQ(kt_timer_display_s(&t, T0 + 10000), 0);
}

static void test_progress(void)
{
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 100, T0);
    CHECK_EQ(kt_timer_progress_permille(&t, T0), 0);
    CHECK_EQ(kt_timer_progress_permille(&t, T0 + S(25)), 250);
    CHECK_EQ(kt_timer_progress_permille(&t, T0 + S(100)), 1000);
    CHECK_EQ(kt_timer_progress_permille(&t, T0 + S(500)), 1000);
}

static void test_time_jump_keeps_remaining(void)
{
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 600, T0);
    // SNTP says the clock was 45 s slow: clock steps forward 45 s.
    const int64_t delta = S(45);
    kt_timer_time_jump(&t, delta);
    CHECK_EQ(kt_timer_remaining_ms(&t, T0 + S(100) + delta), S(500));
    ev(&t, KT_EV_TICK, 0, T0 + S(599) + delta);
    CHECK_EQ(t.state, KT_STATE_RUNNING);
}

static void test_overdue_and_alarm_levels(void)
{
    kt_timer_t t;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 60, T0);
    ev(&t, KT_EV_TICK, 0, T0 + S(62));  // tick arrived 2 s late
    CHECK_EQ(kt_timer_overdue_ms(&t, T0 + S(62)), S(2));

    CHECK_EQ(kt_alarm_level(-1), KT_ALARM_SILENT);
    CHECK_EQ(kt_alarm_level(0), KT_ALARM_GENTLE);
    CHECK_EQ(kt_alarm_level(S(19)), KT_ALARM_GENTLE);
    CHECK_EQ(kt_alarm_level(S(20)), KT_ALARM_NOTICE);
    CHECK_EQ(kt_alarm_level(S(60)), KT_ALARM_URGENT);
    CHECK_EQ(kt_alarm_level(MIN(5)), KT_ALARM_MAX);
    CHECK_EQ(kt_alarm_level(MIN(30)), KT_ALARM_REMINDER);
    CHECK_EQ(kt_alarm_level(MIN(61)), KT_ALARM_SILENT);
}

// ---- Persistence ------------------------------------------------------------------

static void test_restore_running_resumes(void)
{
    kt_timer_t t, r;
    kt_saved_t s;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 600, T0);
    kt_timer_save(&t, T0, &s);

    // Brownout; boots 90 s later.
    CHECK(kt_timer_restore(&r, &s, T0 + S(90), true));
    CHECK_EQ(r.state, KT_STATE_RUNNING);
    CHECK_EQ(kt_timer_remaining_ms(&r, T0 + S(90)), S(510));
    CHECK_EQ(r.last_s, 600);
    CHECK_EQ(kt_timer_progress_permille(&r, T0 + S(300)), 500);
}

static void test_restore_running_past_end_alarms(void)
{
    kt_timer_t t, r;
    kt_saved_t s;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 60, T0);
    kt_timer_save(&t, T0, &s);

    CHECK(kt_timer_restore(&r, &s, T0 + MIN(4), true));
    CHECK_EQ(r.state, KT_STATE_ALARMING);
    CHECK_EQ(kt_timer_overdue_ms(&r, T0 + MIN(4)), MIN(3));  // "done 3 min ago"
}

static void test_restore_running_without_clock_pauses(void)
{
    kt_timer_t t, r;
    kt_saved_t s;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 600, T0);
    kt_timer_save(&t, T0 + S(100), &s);  // periodic save while running

    CHECK(kt_timer_restore(&r, &s, 0, false));  // RTC lost: clock reads ~1970
    CHECK_EQ(r.state, KT_STATE_PAUSED);
    CHECK_EQ(kt_timer_remaining_ms(&r, 0), S(500));
}

static void test_restore_clock_went_backwards_pauses(void)
{
    kt_timer_t t, r;
    kt_saved_t s;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 600, T0);
    kt_timer_save(&t, T0, &s);
    // "Valid" clock that is a year behind would mean a 1-year timer. Refuse.
    CHECK(kt_timer_restore(&r, &s, T0 - S(365LL * 86400), true));
    CHECK_EQ(r.state, KT_STATE_PAUSED);
    CHECK_EQ(kt_timer_remaining_ms(&r, 0), S(600));
}

static void test_restore_small_rollback_and_rtc_resolution(void)
{
    kt_timer_t t, r;
    kt_saved_t s;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 300, T0);
    kt_timer_save(&t, T0 + MIN(1), &s);
    CHECK(kt_timer_restore(&r, &s, s.saved_at_ms - MIN(60), true));
    CHECK_EQ(r.state, KT_STATE_PAUSED);
    CHECK_EQ(r.remaining_ms, MIN(4));
    kt_saved_t relative;
    kt_timer_save_with_clock(&t, T0 + MIN(1), false, &relative);
    CHECK(kt_timer_restore(&r, &relative, T0 + MIN(90), true));
    CHECK_EQ(r.state, KT_STATE_PAUSED);
    CHECK_EQ(r.remaining_ms, MIN(4));
    CHECK(kt_timer_restore(&r, &s, s.saved_at_ms - 999, true));
    CHECK_EQ(r.state, KT_STATE_RUNNING);
    CHECK(kt_timer_restore(&r, &s, s.saved_at_ms - 1000, true));
    CHECK_EQ(r.state, KT_STATE_PAUSED);
}

static void test_extended_run_roundtrips(void)
{
    kt_timer_t t, r;
    kt_saved_t s;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, KT_MAX_DURATION_S, T0);
    for (int i = 1; i <= 32; i++) {
        int64_t now = T0 + i * S(23 * 3600);
        ev(&t, KT_EV_ADD_TIME, KT_MAX_DURATION_S, now);
        kt_timer_save(&t, now, &s);
        CHECK(kt_timer_restore(&r, &s, now, true));
        CHECK_EQ(r.state, KT_STATE_RUNNING);
        CHECK_EQ(kt_timer_remaining_ms(&r, now), S(KT_MAX_DURATION_S));
    }
    CHECK_EQ(t.total_ms, INT32_MAX);
}

static void test_restore_paused_alarming_and_transients(void)
{
    kt_timer_t t, r;
    kt_saved_t s;

    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 600, T0);
    ev(&t, KT_EV_PAUSE, 0, T0 + S(100));
    kt_timer_save(&t, T0 + S(100), &s);
    CHECK(kt_timer_restore(&r, &s, T0 + MIN(60), true));
    CHECK_EQ(r.state, KT_STATE_PAUSED);
    CHECK_EQ(kt_timer_remaining_ms(&r, T0 + MIN(60)), S(500));

    ev(&t, KT_EV_RESUME, 0, T0 + S(100));
    ev(&t, KT_EV_TICK, 0, T0 + S(600));
    CHECK_EQ(t.state, KT_STATE_ALARMING);
    kt_timer_save(&t, T0 + S(600), &s);
    CHECK(kt_timer_restore(&r, &s, T0 + S(700), true));
    CHECK_EQ(r.state, KT_STATE_ALARMING);
    CHECK_EQ(kt_timer_overdue_ms(&r, T0 + S(700)), S(100));

    kt_timer_init(&t, 120, T0);
    ev(&t, KT_EV_EDIT, 0, T0);
    kt_timer_save(&t, T0, &s);
    CHECK(kt_timer_restore(&r, &s, T0, true));
    CHECK_EQ(r.state, KT_STATE_IDLE);  // half-set times are not restored
    CHECK_EQ(r.last_s, 120);
}

static void test_restore_rejects_corruption(void)
{
    kt_timer_t t, r;
    kt_saved_t s;
    kt_timer_init(&t, 0, T0);
    ev(&t, KT_EV_START, 600, T0);
    kt_timer_save(&t, T0, &s);

    kt_saved_t bad = s;
    bad.end_ms += 1;  // bit rot
    CHECK(!kt_timer_restore(&r, &bad, T0, true));
    CHECK_EQ(r.state, KT_STATE_IDLE);

    bad = s;
    bad.version = 99;
    CHECK(!kt_timer_restore(&r, &bad, T0, true));

    kt_saved_t zero;
    memset(&zero, 0, sizeof(zero));  // empty NVS blob
    CHECK(!kt_timer_restore(&r, &zero, T0, true));
}

// ---- Button -----------------------------------------------------------------------

static void test_button_short_and_long(void)
{
    kt_button_t b;
    kt_button_init(&b, 30, 1500);
    int64_t t = 1000;

    CHECK_EQ(kt_button_update(&b, true, t), KT_BTN_NONE);  // first sample: not yet stable
    CHECK_EQ(kt_button_update(&b, true, t + 50), KT_BTN_NONE);
    CHECK(kt_button_is_down(&b));
    CHECK_EQ(kt_button_update(&b, false, t + 300), KT_BTN_NONE);
    CHECK_EQ(kt_button_update(&b, false, t + 350), KT_BTN_SHORT);  // fires on release
    CHECK_EQ(kt_button_update(&b, false, t + 400), KT_BTN_NONE);

    t = 5000;
    kt_button_update(&b, true, t);
    kt_button_update(&b, true, t + 50);
    CHECK_EQ(kt_button_update(&b, true, t + 1450), KT_BTN_NONE);
    CHECK_EQ(kt_button_update(&b, true, t + 1500), KT_BTN_LONG);  // fires while held
    CHECK_EQ(kt_button_update(&b, true, t + 3000), KT_BTN_NONE);  // only once
    kt_button_update(&b, false, t + 3050);
    CHECK_EQ(kt_button_update(&b, false, t + 3100), KT_BTN_NONE);  // no short after long
}

static void test_button_release_before_long_threshold(void)
{
    kt_button_t b;
    kt_button_init(&b, 30, 1500);
    CHECK_EQ(kt_button_update(&b, true, 0), KT_BTN_NONE);
    CHECK_EQ(kt_button_update(&b, true, 50), KT_BTN_NONE);
    CHECK_EQ(kt_button_update(&b, false, 1495), KT_BTN_NONE);
    CHECK_EQ(kt_button_update(&b, false, 1505), KT_BTN_NONE);
    CHECK_EQ(kt_button_update(&b, false, 1530), KT_BTN_SHORT);
}

static void test_button_ignores_bounce(void)
{
    kt_button_t b;
    kt_button_init(&b, 30, 1500);
    // Bounce: raw toggles faster than the debounce time.
    CHECK_EQ(kt_button_update(&b, true, 0), KT_BTN_NONE);
    CHECK_EQ(kt_button_update(&b, false, 10), KT_BTN_NONE);
    CHECK_EQ(kt_button_update(&b, true, 20), KT_BTN_NONE);
    CHECK_EQ(kt_button_update(&b, false, 25), KT_BTN_NONE);
    CHECK(!kt_button_is_down(&b));
    CHECK_EQ(kt_button_update(&b, false, 100), KT_BTN_NONE);
    CHECK(!kt_button_is_down(&b));
}

// ---- Formatting and dial ----------------------------------------------------------

static void test_format_duration(void)
{
    char buf[16];
    kt_format_duration(0, buf, sizeof buf);
    CHECK_STR(buf, "0:00");
    kt_format_duration(5, buf, sizeof buf);
    CHECK_STR(buf, "0:05");
    kt_format_duration(245, buf, sizeof buf);
    CHECK_STR(buf, "4:05");
    kt_format_duration(3599, buf, sizeof buf);
    CHECK_STR(buf, "59:59");
    kt_format_duration(3600, buf, sizeof buf);
    CHECK_STR(buf, "1h00");  // never "1:00", which is one minute
    kt_format_duration(60, buf, sizeof buf);
    CHECK_STR(buf, "1:00");
    kt_format_duration(5401, buf, sizeof buf);  // 1:30:01 -> rounds up
    CHECK_STR(buf, "1h31");
    kt_format_duration(KT_MAX_DURATION_S, buf, sizeof buf);
    CHECK_STR(buf, "24h00");
    CHECK(kt_duration_shows_hours(3600));
    CHECK(!kt_duration_shows_hours(3599));
}

static void test_format_clock(void)
{
    char buf[16];
    kt_format_clock(18, 42, true, buf, sizeof buf);
    CHECK_STR(buf, "18:42");
    kt_format_clock(18, 42, false, buf, sizeof buf);
    CHECK_STR(buf, "6:42");
    kt_format_clock(0, 5, false, buf, sizeof buf);
    CHECK_STR(buf, "12:05");
    kt_format_clock(7, 5, true, buf, sizeof buf);
    CHECK_STR(buf, "07:05");
}

static void test_dial_steps(void)
{
    CHECK_EQ(kt_dial_step(0, +1), 10);
    CHECK_EQ(kt_dial_step(0, -1), 0);
    CHECK_EQ(kt_dial_step(110, +1), 120);
    CHECK_EQ(kt_dial_step(120, +1), 150);
    CHECK_EQ(kt_dial_step(120, -1), 110);
    CHECK_EQ(kt_dial_step(600, +1), 660);
    CHECK_EQ(kt_dial_step(600, -1), 570);
    CHECK_EQ(kt_dial_step(3600, +1), 3900);
    CHECK_EQ(kt_dial_step(3600, -1), 3540);
    CHECK_EQ(kt_dial_step(10800, +1), 11700);
    CHECK_EQ(kt_dial_step(10800, -1), 10500);
    CHECK_EQ(kt_dial_step(KT_MAX_DURATION_S, +1), KT_MAX_DURATION_S);
    CHECK_EQ(kt_dial_step(125, +1), 150);  // off-grid snaps
    CHECK_EQ(kt_dial_step(125, -1), 120);

    // Walking up then down returns to the start, and never gets stuck.
    int32_t v = 0;
    int steps = 0;
    while (v < KT_MAX_DURATION_S && steps < 1000) {
        int32_t n = kt_dial_step(v, +1);
        CHECK(n > v);
        v = n;
        steps++;
    }
    CHECK_EQ(v, KT_MAX_DURATION_S);
    CHECK(steps < 200);  // 0 -> 24 h in a sane number of detents
    while (v > 0) {
        int32_t n = kt_dial_step(v, -1);
        if (!(n < v)) {
            CHECK(n < v);
            break;
        }
        v = n;
    }
    CHECK_EQ(v, 0);
}

// ---- Chimes / synth ---------------------------------------------------------------

static size_t render_all(const kt_note_t *n, size_t count, int volume, int *peak)
{
    static kt_synth_t s;
    static int16_t buf[512];
    kt_synth_start(&s, n, count, 16000, volume);
    size_t total = 0, got;
    *peak = 0;
    while ((got = kt_synth_render(&s, buf, 512)) > 0) {
        for (size_t i = 0; i < got; i++) {
            const int a = buf[i] < 0 ? -buf[i] : buf[i];
            if (a > *peak) *peak = a;
        }
        total += got;
        if (total > 16000 * 10) break;  // must finish well before 10 s
    }
    return total;
}

static void test_chimes_render_and_finish(void)
{
    for (unsigned i = 0; i < KT_CHIME_COUNT; i++) {
        const kt_chime_t *c = kt_chime(i);
        int peak;
        const size_t frames = render_all(c->notes, c->count, 100, &peak);
        const uint32_t ms = kt_synth_length_ms(c->notes, c->count);
        CHECK(frames > 0);
        CHECK(frames < 16000 * 4);  // under 4 s
        // Rendered length matches the declared length within a few ms.
        const long diff = (long)(frames * 1000 / 16000) - (long)ms;
        CHECK(diff > -5 && diff < 5);
        CHECK(peak > 8000);   // audible
        CHECK(peak < 32700);  // limiter: no hard clipping
    }
    CHECK(kt_chime(5) == kt_chime(1));  // wraps
}

static void test_chimes_differ(void)
{
    // Different note sequences or rhythms for every pair.
    for (unsigned a = 0; a < KT_CHIME_COUNT; a++) {
        for (unsigned b = a + 1; b < KT_CHIME_COUNT; b++) {
            const kt_chime_t *x = kt_chime(a), *y = kt_chime(b);
            CHECK(x->count != y->count || memcmp(x->notes, y->notes, x->count * sizeof(kt_note_t)) != 0);
        }
    }
}

static void test_synth_volume_and_click(void)
{
    const kt_chime_t *c = kt_chime(0);
    int loud, soft, silent;
    render_all(c->notes, c->count, 100, &loud);
    render_all(c->notes, c->count, 25, &soft);
    render_all(c->notes, c->count, 0, &silent);
    CHECK(soft < loud / 2);
    CHECK_EQ(silent, 0);

    const kt_note_t click = {2400, 6, 0};
    int peak;
    const size_t frames = render_all(&click, 1, 50, &peak);
    CHECK(frames <= 16000 * 10 / 1000);  // a 6 ms click stays a click, no bell tail
    CHECK(peak > 0);

    // Soft UI tones: the detent click stays a click, and a soft cue is no louder than the
    // bell it replaced at the same volume.
    const kt_note_t soft_click = {1400, 10, KT_NOTE_SOFT};
    CHECK(render_all(&soft_click, 1, 12, &peak) <= 16000 * 12 / 1000);
    CHECK(peak > 0);
    const kt_note_t bell_cue = {1047, 130, 0}, soft_cue = {1047, 130, KT_NOTE_SOFT};
    int bell_peak, soft_peak;
    render_all(&bell_cue, 1, 50, &bell_peak);
    render_all(&soft_cue, 1, 50, &soft_peak);
    CHECK(soft_peak > 0);
    CHECK(soft_peak <= bell_peak * 12 / 10);

    const kt_note_t rest_only = {0, 200, 0};
    CHECK_EQ(render_all(&rest_only, 1, 100, &peak), 0);
}

int main(void)
{
    RUN(test_init_is_idle);
    RUN(test_button_only_flow);
    RUN(test_setting_default_and_edit);
    RUN(test_setting_timeout_resets_on_edit);
    RUN(test_presets_start_directly);
    RUN(test_repeat_last);
    RUN(test_add_time_running_and_paused);
    RUN(test_add_time_is_capped);
    RUN(test_snooze_from_alarm);
    RUN(test_expiry_detected_on_any_event);
    RUN(test_long_press_cancels);
    RUN(test_invalid_events_are_flagged);
    RUN(test_unattended_alarm_gives_up);
    RUN(test_missed_alarm_mark);
    RUN(test_display_rounds_up);
    RUN(test_progress);
    RUN(test_time_jump_keeps_remaining);
    RUN(test_overdue_and_alarm_levels);
    RUN(test_restore_running_resumes);
    RUN(test_restore_running_past_end_alarms);
    RUN(test_restore_running_without_clock_pauses);
    RUN(test_restore_clock_went_backwards_pauses);
    RUN(test_restore_small_rollback_and_rtc_resolution);
    RUN(test_extended_run_roundtrips);
    RUN(test_restore_paused_alarming_and_transients);
    RUN(test_restore_rejects_corruption);
    RUN(test_button_short_and_long);
    RUN(test_button_ignores_bounce);
    RUN(test_button_release_before_long_threshold);
    RUN(test_format_duration);
    RUN(test_format_clock);
    RUN(test_dial_steps);
    RUN(test_chimes_render_and_finish);
    RUN(test_chimes_differ);
    RUN(test_synth_volume_and_click);

    printf("\n%d checks, %d failures\n", kt_test_checks, kt_test_failures);
    return kt_test_failures ? 1 : 0;
}
