#include "kt/button.h"

#include <string.h>

void kt_button_init(kt_button_t *b, uint16_t debounce_ms, uint16_t long_ms)
{
    memset(b, 0, sizeof(*b));
    b->debounce_ms = debounce_ms;
    b->long_ms = long_ms;
}

kt_btn_gesture_t kt_button_update(kt_button_t *b, bool pressed, int64_t now_ms)
{
    if (pressed != b->raw) {
        b->raw = pressed;
        b->raw_change_ms = now_ms;
    }

    if (b->raw != b->stable && now_ms - b->raw_change_ms >= b->debounce_ms) {
        b->stable = b->raw;
        if (b->stable) {
            b->press_ms = b->raw_change_ms;
            b->long_fired = false;
        } else if (!b->long_fired) {
            return KT_BTN_SHORT;
        }
    }

    if (b->raw && b->stable && !b->long_fired && now_ms - b->press_ms >= b->long_ms) {
        b->long_fired = true;
        return KT_BTN_LONG;
    }
    return KT_BTN_NONE;
}
