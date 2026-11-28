#include "kt/timer.h"

#include <string.h>

#include "kt/alarm.h"

static int32_t clamp_s(int64_t s)
{
    if (s < 0) return 0;
    if (s > KT_MAX_DURATION_S) return KT_MAX_DURATION_S;
    return (int32_t)s;
}

static void enter(kt_timer_t *t, kt_state_t s, int64_t now_ms)
{
    t->state = s;
    t->state_since_ms = now_ms;
}

static unsigned start(kt_timer_t *t, int32_t secs, int64_t now_ms, bool remember)
{
    secs = clamp_s(secs);
    if (secs <= 0) return KT_R_IGNORED;
    t->end_ms = now_ms + (int64_t)secs * 1000;
    t->total_ms = secs * 1000;
    t->remaining_ms = 0;
    if (remember) t->last_s = secs;
    t->missed_ms = 0;
    enter(t, KT_STATE_RUNNING, now_ms);
    return KT_R_CHANGED | KT_R_PERSIST;
}

static unsigned open_setter(kt_timer_t *t, int64_t now_ms)
{
    t->set_s = t->last_s > 0 ? t->last_s : KT_DEFAULT_DURATION_S;
    enter(t, KT_STATE_SETTING, now_ms);
    return KT_R_CHANGED;
}

static unsigned go_idle(kt_timer_t *t, int64_t now_ms)
{
    t->end_ms = 0;
    t->remaining_ms = 0;
    t->total_ms = 0;
    enter(t, KT_STATE_IDLE, now_ms);
    return KT_R_CHANGED | KT_R_PERSIST;
}

// Extend a run by `secs`, capping what is left at the maximum duration.
static int32_t capped_add_ms(int32_t left_ms, int32_t secs)
{
    int64_t left = (int64_t)left_ms + (int64_t)secs * 1000;
    const int64_t max = (int64_t)KT_MAX_DURATION_S * 1000;
    if (left > max) left = max;
    return (int32_t)left;
}

static int32_t extended_total(int32_t total, int32_t added)
{
    return total > INT32_MAX - added ? INT32_MAX : total + added;
}

void kt_timer_init(kt_timer_t *t, int32_t last_s, int64_t now_ms)
{
    memset(t, 0, sizeof(*t));
    t->last_s = clamp_s(last_s);
    enter(t, KT_STATE_IDLE, now_ms);
}

unsigned kt_timer_handle(kt_timer_t *t, const kt_event_t *ev, int64_t now_ms)
{
    unsigned r = KT_R_NONE;

    // A run that has passed its end is alarming, whatever event arrives first.
    if (t->state == KT_STATE_RUNNING && now_ms >= t->end_ms) {
        t->alarm_start_ms = t->end_ms;
        enter(t, KT_STATE_ALARMING, now_ms);
        r |= KT_R_CHANGED | KT_R_PERSIST | KT_R_ALARM_START;
        if (ev->type == KT_EV_TICK) return r;
    }

    switch (t->state) {
    case KT_STATE_IDLE:
        switch (ev->type) {
        case KT_EV_BUTTON:
        case KT_EV_EDIT: return r | open_setter(t, now_ms);
        case KT_EV_START: return r | start(t, ev->arg, now_ms, true);
        case KT_EV_REPEAT_LAST: return r | start(t, t->last_s, now_ms, true);
        case KT_EV_BUTTON_LONG:
        case KT_EV_CANCEL:
            if (t->missed_ms == 0) return ev->type == KT_EV_CANCEL ? r : r | KT_R_IGNORED;
            t->missed_ms = 0;  // "rang at ..." has been seen
            return r | KT_R_CHANGED | KT_R_PERSIST;
        case KT_EV_TICK: return r;
        default: return r | KT_R_IGNORED;
        }

    case KT_STATE_SETTING:
        switch (ev->type) {
        case KT_EV_SET_DURATION:
            t->set_s = clamp_s(ev->arg);
            t->state_since_ms = now_ms;
            return r | KT_R_CHANGED;
        case KT_EV_ADJUST:
            t->set_s = clamp_s((int64_t)t->set_s + ev->arg);
            t->state_since_ms = now_ms;
            return r | KT_R_CHANGED;
        case KT_EV_START:
            return r | start(t, ev->arg > 0 ? ev->arg : t->set_s, now_ms, true);
        case KT_EV_BUTTON: return r | start(t, t->set_s, now_ms, true);
        case KT_EV_REPEAT_LAST: return r | start(t, t->last_s, now_ms, true);
        case KT_EV_BUTTON_LONG:
            t->missed_ms = 0;  // the ready header still shows "rang at" while editing
            return r | go_idle(t, now_ms);
        case KT_EV_CANCEL: return r | go_idle(t, now_ms);
        case KT_EV_TICK:
            if (now_ms - t->state_since_ms >= KT_SETTING_TIMEOUT_MS) return r | go_idle(t, now_ms);
            return r;
        default: return r | KT_R_IGNORED;
        }

    case KT_STATE_RUNNING:
        switch (ev->type) {
        case KT_EV_BUTTON:
        case KT_EV_PAUSE:
            t->remaining_ms = (int32_t)(t->end_ms - now_ms);
            enter(t, KT_STATE_PAUSED, now_ms);
            return r | KT_R_CHANGED | KT_R_PERSIST;
        case KT_EV_ADD_TIME: {
            if (ev->arg <= 0) return r | KT_R_IGNORED;
            const int32_t left = capped_add_ms((int32_t)(t->end_ms - now_ms), ev->arg);
            t->total_ms = extended_total(t->total_ms, left - (int32_t)(t->end_ms - now_ms));
            t->end_ms = now_ms + left;
            return r | KT_R_CHANGED | KT_R_PERSIST;
        }
        case KT_EV_BUTTON_LONG:
        case KT_EV_CANCEL: return r | go_idle(t, now_ms);
        case KT_EV_TICK: return r;
        default: return r | KT_R_IGNORED;
        }

    case KT_STATE_PAUSED:
        switch (ev->type) {
        case KT_EV_BUTTON:
        case KT_EV_RESUME:
            t->end_ms = now_ms + t->remaining_ms;
            t->remaining_ms = 0;
            enter(t, KT_STATE_RUNNING, now_ms);
            return r | KT_R_CHANGED | KT_R_PERSIST;
        case KT_EV_ADD_TIME: {
            if (ev->arg <= 0) return r | KT_R_IGNORED;
            const int32_t left = capped_add_ms(t->remaining_ms, ev->arg);
            t->total_ms = extended_total(t->total_ms, left - t->remaining_ms);
            t->remaining_ms = left;
            return r | KT_R_CHANGED | KT_R_PERSIST;
        }
        case KT_EV_BUTTON_LONG:
        case KT_EV_CANCEL: return r | go_idle(t, now_ms);
        case KT_EV_TICK: return r;
        default: return r | KT_R_IGNORED;
        }

    case KT_STATE_ALARMING:
        switch (ev->type) {
        case KT_EV_BUTTON:
        case KT_EV_BUTTON_LONG:
        case KT_EV_DISMISS:
            enter(t, KT_STATE_DISMISSED, now_ms);
            return r | KT_R_CHANGED | KT_R_PERSIST | KT_R_ALARM_STOP;
        case KT_EV_ADD_TIME:
            // Snooze: a fresh short run. Keeps last_s as the original duration.
            return r | start(t, ev->arg, now_ms, false) | KT_R_ALARM_STOP;
        case KT_EV_CANCEL: return r | go_idle(t, now_ms) | KT_R_ALARM_STOP;
        case KT_EV_TICK:
            // Unattended for an hour: stop, so the puck can dim and power down. Remember
            // when it rang, so whoever comes back sees that a timer finished.
            if (now_ms - t->alarm_start_ms >= KT_ALARM_GIVE_UP_MS) {
                t->missed_ms = t->alarm_start_ms;
                return r | go_idle(t, now_ms) | KT_R_ALARM_STOP;
            }
            return r;
        default: return r | KT_R_IGNORED;
        }

    case KT_STATE_DISMISSED:
        switch (ev->type) {
        case KT_EV_BUTTON:
        case KT_EV_EDIT: return r | open_setter(t, now_ms);
        case KT_EV_START: return r | start(t, ev->arg, now_ms, true);
        case KT_EV_REPEAT_LAST: return r | start(t, t->last_s, now_ms, true);
        case KT_EV_CANCEL:
        case KT_EV_BUTTON_LONG: return r | go_idle(t, now_ms);
        case KT_EV_TICK:
            if (now_ms - t->state_since_ms >= KT_DISMISSED_TIMEOUT_MS) return r | go_idle(t, now_ms);
            return r;
        default: return r | KT_R_IGNORED;
        }
    }
    return r | KT_R_IGNORED;
}

void kt_timer_time_jump(kt_timer_t *t, int64_t delta_ms)
{
    if (t->state == KT_STATE_RUNNING) t->end_ms += delta_ms;
    if (t->state == KT_STATE_ALARMING || t->state == KT_STATE_DISMISSED) t->alarm_start_ms += delta_ms;
    if (t->missed_ms != 0) t->missed_ms += delta_ms;
    t->state_since_ms += delta_ms;
}

int32_t kt_timer_remaining_ms(const kt_timer_t *t, int64_t now_ms)
{
    switch (t->state) {
    case KT_STATE_RUNNING: {
        const int64_t left = t->end_ms - now_ms;
        return left > 0 ? (int32_t)left : 0;
    }
    case KT_STATE_PAUSED: return t->remaining_ms;
    case KT_STATE_SETTING: return t->set_s * 1000;
    default: return 0;
    }
}

int32_t kt_timer_display_s(const kt_timer_t *t, int64_t now_ms)
{
    const int32_t ms = kt_timer_remaining_ms(t, now_ms);
    return (ms + 999) / 1000;
}

int32_t kt_timer_progress_permille(const kt_timer_t *t, int64_t now_ms)
{
    if (t->state != KT_STATE_RUNNING && t->state != KT_STATE_PAUSED) return 0;
    if (t->total_ms <= 0) return 0;
    const int64_t left = kt_timer_remaining_ms(t, now_ms);
    int64_t p = ((int64_t)t->total_ms - left) * 1000 / t->total_ms;
    if (p < 0) p = 0;
    if (p > 1000) p = 1000;
    return (int32_t)p;
}

int64_t kt_timer_overdue_ms(const kt_timer_t *t, int64_t now_ms)
{
    if (t->state != KT_STATE_ALARMING) return 0;
    const int64_t d = now_ms - t->alarm_start_ms;
    return d > 0 ? d : 0;
}

const char *kt_state_name(kt_state_t s)
{
    switch (s) {
    case KT_STATE_IDLE: return "idle";
    case KT_STATE_SETTING: return "setting";
    case KT_STATE_RUNNING: return "running";
    case KT_STATE_PAUSED: return "paused";
    case KT_STATE_ALARMING: return "alarming";
    case KT_STATE_DISMISSED: return "dismissed";
    }
    return "?";
}

// ---- Persistence ------------------------------------------------------------------

static uint32_t fnv1a(const void *data, size_t len)
{
    const uint8_t *p = data;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static uint32_t saved_checksum(const kt_saved_t *s)
{
    return fnv1a(s, offsetof(kt_saved_t, checksum));
}

void kt_timer_save_with_clock(const kt_timer_t *t, int64_t now_ms, bool clock_valid, kt_saved_t *out)
{
    memset(out, 0, sizeof(*out));
    out->version = KT_SAVED_VERSION;
    out->state = (uint8_t)t->state;
    out->clock_unknown = !clock_valid;
    out->last_s = t->last_s;
    out->end_ms = t->end_ms;
    out->remaining_ms = t->remaining_ms;
    out->total_ms = t->total_ms;
    out->alarm_start_ms = t->alarm_start_ms;
    out->saved_at_ms = now_ms;
    out->remaining_at_save_ms = kt_timer_remaining_ms(t, now_ms);
    out->missed_ms = t->missed_ms;
    out->checksum = saved_checksum(out);
}

static bool saved_is_sane(const kt_saved_t *s)
{
    const int32_t max_ms = KT_MAX_DURATION_S * 1000;
    if (s->version != KT_SAVED_VERSION) return false;
    if (s->checksum != saved_checksum(s)) return false;
    if (s->state > KT_STATE_DISMISSED) return false;
    if (s->last_s < 0 || s->last_s > KT_MAX_DURATION_S) return false;
    if (s->remaining_ms < 0 || s->remaining_ms > max_ms) return false;
    if (s->total_ms < 0) return false;
    if (s->remaining_at_save_ms < 0 || s->remaining_at_save_ms > max_ms) return false;
    return true;
}

bool kt_timer_restore(kt_timer_t *t, const kt_saved_t *in, int64_t now_ms, bool time_valid)
{
    if (!saved_is_sane(in)) {
        kt_timer_init(t, 0, now_ms);
        return false;
    }
    kt_timer_init(t, in->last_s, now_ms);
    t->total_ms = in->total_ms;
    // PCF85063 has one-second resolution. A larger rollback invalidates absolute deadlines.
    if (in->clock_unknown || (now_ms < in->saved_at_ms &&
        (uint64_t)in->saved_at_ms - (uint64_t)now_ms >= 1000)) time_valid = false;
    t->missed_ms = time_valid ? in->missed_ms : 0;  // a time of day needs a clock

    switch ((kt_state_t)in->state) {
    case KT_STATE_PAUSED:
        t->remaining_ms = in->remaining_ms;
        enter(t, KT_STATE_PAUSED, now_ms);
        break;

    case KT_STATE_RUNNING: {
        const int64_t left = in->end_ms - now_ms;
        const int64_t max_ms = (int64_t)KT_MAX_DURATION_S * 1000;
        if (!time_valid || left > max_ms + 999) {
            // Clock lost or nonsense (went backwards): freeze at last known value.
            t->remaining_ms = in->remaining_at_save_ms;
            enter(t, KT_STATE_PAUSED, now_ms);
        } else if (left <= 0) {
            t->alarm_start_ms = in->end_ms;
            enter(t, KT_STATE_ALARMING, now_ms);
        } else {
            t->end_ms = left > max_ms ? now_ms + max_ms : in->end_ms;
            enter(t, KT_STATE_RUNNING, now_ms);
        }
        break;
    }

    case KT_STATE_ALARMING:
        t->alarm_start_ms = time_valid ? in->alarm_start_ms : now_ms;
        if (t->alarm_start_ms > now_ms) t->alarm_start_ms = now_ms;
        enter(t, KT_STATE_ALARMING, now_ms);
        break;

    default:  // IDLE, SETTING, DISMISSED all come back idle
        t->total_ms = 0;
        break;
    }
    return true;
}
