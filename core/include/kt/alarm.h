// Alarm escalation schedule: how urgent the alarm should be after it has been
// overdue for a while. The audio layer maps each level to volume and pattern.

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    KT_ALARM_SILENT = 0,  // gave up (over an hour); screen still shows "done"
    KT_ALARM_GENTLE,      // soft chime, long gaps
    KT_ALARM_NOTICE,      // louder, shorter gaps
    KT_ALARM_URGENT,      // loud, fast repeats
    KT_ALARM_MAX,         // full volume, continuous pattern
    KT_ALARM_REMINDER,    // after the loud phase: one soft chime per minute
} kt_alarm_level_t;

#define KT_ALARM_GENTLE_UNTIL_MS (20 * 1000)
#define KT_ALARM_NOTICE_UNTIL_MS (45 * 1000)
#define KT_ALARM_URGENT_UNTIL_MS (90 * 1000)
#define KT_ALARM_MAX_UNTIL_MS (10 * 60 * 1000)
#define KT_ALARM_REMINDER_UNTIL_MS (60 * 60 * 1000)

kt_alarm_level_t kt_alarm_level(int64_t overdue_ms);

#ifdef __cplusplus
}
#endif
