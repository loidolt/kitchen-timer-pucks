// Kitchen timer core: state machine and time math.
//
// Pure C11, no ESP-IDF or LVGL dependencies, so it runs in host unit tests and in the
// simulator unchanged.
//
// Time model: every call takes `now_ms`, wall-clock UTC milliseconds since the Unix
// epoch, from one clock source owned by the caller. A running timer stores its absolute
// end time, never a countdown, so it survives sleep and resets. If the wall clock is
// stepped (SNTP correction), call kt_timer_time_jump() so remaining time is unaffected.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KT_DEFAULT_DURATION_S (5 * 60)
#define KT_MAX_DURATION_S (24 * 60 * 60)

// Auto-return to idle when a time is set but never started.
#define KT_SETTING_TIMEOUT_MS (2 * 60 * 1000)
// How long the "done" screen stays after dismiss before returning to idle.
#define KT_DISMISSED_TIMEOUT_MS (5 * 1000)

typedef enum {
    KT_STATE_IDLE = 0,   // nothing set; screen may sleep
    KT_STATE_SETTING,    // choosing a duration
    KT_STATE_RUNNING,    // counting down to end_ms
    KT_STATE_PAUSED,     // frozen with remaining_ms left
    KT_STATE_ALARMING,   // reached zero, alarm sounding; idle again after KT_ALARM_GIVE_UP_MS
    KT_STATE_DISMISSED,  // alarm acknowledged; brief "done" screen, then idle
} kt_state_t;

typedef enum {
    KT_EV_TICK = 0,       // periodic; drives RUNNING -> ALARMING, timeouts, alarm give-up
    KT_EV_BUTTON,         // primary button short press (context action)
    KT_EV_BUTTON_LONG,    // primary button long press (cancel / dismiss; IDLE: clear "rang at")
    KT_EV_EDIT,           // open the setter (from IDLE/DISMISSED); arg ignored
    KT_EV_SET_DURATION,   // SETTING: set duration to arg seconds (dial, preset chip)
    KT_EV_ADJUST,         // SETTING: add arg seconds (may be negative)
    KT_EV_START,          // SETTING: start; or IDLE/DISMISSED: start arg seconds (>0)
    KT_EV_REPEAT_LAST,    // IDLE/SETTING/DISMISSED: start the last-used duration
    KT_EV_PAUSE,          // RUNNING -> PAUSED
    KT_EV_RESUME,         // PAUSED -> RUNNING
    KT_EV_ADD_TIME,       // RUNNING/PAUSED: extend by arg s; ALARMING: snooze arg s
    KT_EV_DISMISS,        // ALARMING -> DISMISSED
    KT_EV_CANCEL,         // any state -> IDLE
} kt_event_type_t;

typedef struct {
    kt_event_type_t type;
    int32_t arg;  // seconds, meaning depends on type
} kt_event_t;

// Bit flags returned by kt_timer_handle().
enum {
    KT_R_NONE = 0,
    KT_R_CHANGED = 1 << 0,      // anything visible changed (state, duration, end)
    KT_R_PERSIST = 1 << 1,      // durable state changed; caller should save
    KT_R_ALARM_START = 1 << 2,  // alarm just began
    KT_R_ALARM_STOP = 1 << 3,   // alarm just ended (dismiss, snooze, cancel, gave up)
    KT_R_IGNORED = 1 << 4,      // event not valid in this state
};

typedef struct {
    kt_state_t state;
    int32_t set_s;           // SETTING: duration on the dial
    int64_t end_ms;          // RUNNING: absolute end time
    int32_t remaining_ms;    // PAUSED: time left
    int32_t total_ms;        // RUNNING/PAUSED: full length incl. added time (progress)
    int64_t alarm_start_ms;  // ALARMING/DISMISSED: when zero was reached
    int64_t state_since_ms;  // when the current state (or last edit) began
    int32_t last_s;          // last started duration, for "repeat last"
    int64_t missed_ms;       // when an alarm that nobody answered began; 0 = none. Cleared by
                             // the next start, or by a long press / cancel while idle
} kt_timer_t;

void kt_timer_init(kt_timer_t *t, int32_t last_s, int64_t now_ms);

// Feed one event. Returns KT_R_* flags.
unsigned kt_timer_handle(kt_timer_t *t, const kt_event_t *ev, int64_t now_ms);

// Convenience wrapper.
static inline unsigned kt_timer_event(kt_timer_t *t, kt_event_type_t type, int32_t arg,
                                      int64_t now_ms)
{
    const kt_event_t ev = {type, arg};
    return kt_timer_handle(t, &ev, now_ms);
}

// Shift stored absolute times after the wall clock was stepped by delta_ms
// (new_clock - old_clock). Keeps remaining time unchanged.
void kt_timer_time_jump(kt_timer_t *t, int64_t delta_ms);

// Milliseconds left. SETTING returns the dial value; ALARMING/IDLE return 0.
int32_t kt_timer_remaining_ms(const kt_timer_t *t, int64_t now_ms);

// Remaining seconds as shown on screen: rounded up, so it reads 0:01 until it is done.
int32_t kt_timer_display_s(const kt_timer_t *t, int64_t now_ms);

// Elapsed fraction of the current run, 0..1000. 0 outside RUNNING/PAUSED.
int32_t kt_timer_progress_permille(const kt_timer_t *t, int64_t now_ms);

// ALARMING: ms since zero was reached; otherwise 0.
int64_t kt_timer_overdue_ms(const kt_timer_t *t, int64_t now_ms);

const char *kt_state_name(kt_state_t s);

// ---- Persistence ------------------------------------------------------------------

#define KT_SAVED_VERSION 2

// Plain-old-data snapshot for NVS. Fixed layout; version + checksum guard it.
typedef struct {
    uint16_t version;
    uint8_t state;
    uint8_t clock_unknown;   // formerly zero-filled padding in version 2
    int32_t last_s;
    int64_t end_ms;
    int32_t remaining_ms;
    int32_t total_ms;
    int64_t alarm_start_ms;
    int64_t saved_at_ms;
    int32_t remaining_at_save_ms;  // fallback if the clock is lost
    int32_t reserved2;
    int64_t missed_ms;
    uint32_t checksum;
} kt_saved_t;

void kt_timer_save_with_clock(const kt_timer_t *t, int64_t now_ms, bool clock_valid, kt_saved_t *out);

// Use when the caller already has a trusted wall clock.
static inline void kt_timer_save(const kt_timer_t *t, int64_t now_ms, kt_saved_t *out)
{
    kt_timer_save_with_clock(t, now_ms, true, out);
}

// Restore after boot. `time_valid` is false when the RTC lost time (battery fully
// removed); a running timer then comes back PAUSED with its last known remaining time.
// Returns false (and inits to IDLE) if the snapshot is corrupt or from another version.
bool kt_timer_restore(kt_timer_t *t, const kt_saved_t *in, int64_t now_ms, bool time_valid);

#ifdef __cplusplus
}
#endif
