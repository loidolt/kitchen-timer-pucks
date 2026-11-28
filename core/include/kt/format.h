// Display formatting and dial step math.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// True when a duration is shown in hours and minutes ("1h10") instead of M:SS.
static inline bool kt_duration_shows_hours(int32_t secs) { return secs >= 3600; }

// Under an hour: "M:SS" ("4:05", "59:59"). An hour or more: "HhMM", minutes rounded up
// so the display never shows less than what is left ("1h31" for 1 h 30 min 1 s). The "h"
// keeps one hour ("1h00") and one minute ("1:00") apart.
// Returns the number of characters written (snprintf semantics).
int kt_format_duration(int32_t secs, char *buf, size_t n);

// Wall clock: "18:42" (24 h) or "6:42" (12 h).
int kt_format_clock(int hour, int minute, bool h24, char *buf, size_t n);

// One detent of the setting dial, dir > 0 up, dir < 0 down. Step size grows with the
// value: 10 s up to 2 min, 30 s to 10 min, 1 min to 1 h, 5 min to 3 h, 15 min to 24 h.
// Off-grid values snap to the next grid point in that direction. Result is clamped to
// 0..KT_MAX_DURATION_S.
int32_t kt_dial_step(int32_t secs, int dir);

#ifdef __cplusplus
}
#endif
