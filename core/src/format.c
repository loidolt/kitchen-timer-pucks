#include "kt/format.h"

#include <stdio.h>

#include "kt/timer.h"

int kt_format_duration(int32_t secs, char *buf, size_t n)
{
    if (secs < 0) secs = 0;
    if (!kt_duration_shows_hours(secs)) {
        return snprintf(buf, n, "%d:%02d", (int)(secs / 60), (int)(secs % 60));
    }
    const int32_t mins = (secs + 59) / 60;
    return snprintf(buf, n, "%d:%02d", (int)(mins / 60), (int)(mins % 60));
}

int kt_format_clock(int hour, int minute, bool h24, char *buf, size_t n)
{
    if (h24) return snprintf(buf, n, "%02d:%02d", hour, minute);
    int h = hour % 12;
    if (h == 0) h = 12;
    return snprintf(buf, n, "%d:%02d", h, minute);
}

typedef struct {
    int32_t upto_s;  // band covers values below this
    int32_t step_s;
} band_t;

// Each band starts on a multiple of its own step, so floor/ceil snapping stays on grid.
static const band_t k_bands[] = {
    {2 * 60, 10},
    {10 * 60, 30},
    {60 * 60, 60},
    {3 * 60 * 60, 5 * 60},
    {KT_MAX_DURATION_S + 1, 15 * 60},
};

static int32_t step_for(int32_t secs, int dir)
{
    for (size_t i = 0; i < sizeof(k_bands) / sizeof(k_bands[0]); i++) {
        // Going up from a band edge uses the band above; going down uses the band below.
        if (dir > 0 ? secs < k_bands[i].upto_s : secs <= k_bands[i].upto_s) return k_bands[i].step_s;
    }
    return k_bands[sizeof(k_bands) / sizeof(k_bands[0]) - 1].step_s;
}

int32_t kt_dial_step(int32_t secs, int dir)
{
    if (secs < 0) secs = 0;
    if (secs > KT_MAX_DURATION_S) secs = KT_MAX_DURATION_S;
    if (dir == 0) return secs;

    const int32_t step = step_for(secs, dir);
    int32_t next = dir > 0 ? (secs / step + 1) * step : ((secs - 1) / step) * step;
    if (secs == 0 && dir < 0) next = 0;
    if (next < 0) next = 0;
    if (next > KT_MAX_DURATION_S) next = KT_MAX_DURATION_S;
    return next;
}
