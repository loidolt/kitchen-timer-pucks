// App controller: glues HAL inputs, the timer core, persistence, alarm sound, screen
// brightness policy and the screen together. Shared by the firmware and the simulator.
// Runs on the LVGL thread.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"
#include "kt/timer.h"

#ifdef __cplusplus
extern "C" {
#endif

// Screen policy timings (ms since the last interaction).
#define APP_DOCK_FACE_AFTER_MS (10 * 1000)       // idle on the dock: dim face
#define APP_DOCK_OFF_AFTER_MS (5 * 60 * 1000)    // idle on the dock: screen off
#define APP_IDLE_DIM_AFTER_MS (30 * 1000)        // idle off the dock: dim
#define APP_IDLE_OFF_AFTER_MS (2 * 60 * 1000)    // idle off the dock: screen off
#define APP_RUN_DIM_AFTER_MS (30 * 1000)         // running: drop to the steady level
#define APP_POWER_OFF_AFTER_MS (45 * 60 * 1000)  // idle off the dock: whole puck off

#define APP_DEFAULT_READY_S (5 * 60)

#define APP_LOW_BATTERY_PCT 15        // warn on screen
#define APP_CRITICAL_BATTERY_MV 3350  // idle off the dock below this: power off

// Everything the screen needs to draw one frame.
typedef struct {
    kt_state_t state;
    int32_t display_s;        // remaining (RUNNING/PAUSED), dial value (SETTING)
    int32_t ready_s;          // value shown on the ready screen
    int32_t progress_pm;      // 0..1000 elapsed
    int32_t last_s;
    bool ready_valid;         // false: hide "ready at"
    int ready_hour, ready_min;
    int32_t overdue_s;        // ALARMING: seconds since zero
    bool clock_24h;
    bool dock_face;           // idle on the dock: show the dim face
    bool screen_off;          // display is off: touch only wakes
    bool low_battery;         // off the dock and under APP_LOW_BATTERY_PCT
    int shift_x, shift_y;     // burn-in pixel shift
    hal_power_t power;
    const hal_puck_config_t *puck;
} app_view_t;

// Create the screen and start the 50 ms controller timer. Restores saved state.
void app_init(void);
// Tear down (simulator uses this to fake a reset/brownout).
void app_deinit(void);

// UI actions (touch). Each counts as user interaction.
void app_send(kt_event_type_t type, int32_t arg);
// Touch on a dark or dim screen: wake it, nothing else.
void app_wake(void);
// Start the time shown on the ready screen.
void app_start_ready(void);

const kt_timer_t *app_timer(void);
int32_t app_ready_s(void);

#ifdef __cplusplus
}
#endif
