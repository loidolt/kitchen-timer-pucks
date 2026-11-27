// Debounced short/long press detector for a polled button.
//
// Feed raw samples at any rate (the board polls the IO expander at ~20 Hz). Times are
// any monotonic milliseconds.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    KT_BTN_NONE = 0,
    KT_BTN_SHORT,  // released before long_ms (fires on release)
    KT_BTN_LONG,   // held for long_ms (fires once, while still held)
} kt_btn_gesture_t;

typedef struct {
    bool raw;            // last raw sample
    bool stable;         // debounced level
    bool long_fired;
    int64_t raw_change_ms;
    int64_t press_ms;
    uint16_t debounce_ms;
    uint16_t long_ms;
} kt_button_t;

void kt_button_init(kt_button_t *b, uint16_t debounce_ms, uint16_t long_ms);
kt_btn_gesture_t kt_button_update(kt_button_t *b, bool pressed, int64_t now_ms);
static inline bool kt_button_is_down(const kt_button_t *b) { return b->stable; }

#ifdef __cplusplus
}
#endif
