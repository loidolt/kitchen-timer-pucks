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
#define APP_PAUSED_OFF_AFTER_MS (10 * 60 * 1000) // paused and untouched: screen off
#define APP_POWER_OFF_AFTER_MS (45 * 60 * 1000)  // idle or paused off the dock: whole puck off
#define APP_DOCK_SHIFT_PX 6                      // largest burn-in offset, also the fill's bleed


#define APP_LOW_BATTERY_PCT 15        // warn on screen
#define APP_CRITICAL_BATTERY_MV 3350  // idle off the dock below this: power off
#define APP_CRITICAL_HOLD_MS 5000     // ...once it has stayed below for this long (load dips don't count)
#define APP_CRITICAL_NOTICE_MS 3000   // then "EMPTY: PUT ON DOCK" shows this long before the puck goes off

#define APP_SETTINGS_CLOSE_AFTER_MS (30 * 1000)
#define APP_UPDATE_CLOSE_AFTER_MS (10 * 60 * 1000)  // FIRMWARE UPDATE page left untouched: stop serving
#define APP_ALARM_HUSH_MS (15 * 1000)  // picker open over the alarm: quiet at most this long after the last touch
#define APP_PAUSED_REMIND_EVERY_MS (60 * 1000)  // paused: a soft double note, while the screen is on
#define APP_PEER_EXPIRE_MS (15 * 1000)       // no refresh from a peer: assume it stopped
#define APP_PEER_CHIME_EVERY_MS (8 * 1000)
#define APP_PEER_CHIME_FOR_MS (3 * 60 * 1000)

typedef enum { APP_VOL_SOFT = 0, APP_VOL_NORMAL, APP_VOL_LOUD } app_volume_t;
// Scales every screen level except the alarm and the empty-battery notice (app.c).
typedef enum { APP_BRIGHT_LOW = 0, APP_BRIGHT_MEDIUM, APP_BRIGHT_HIGH } app_brightness_t;

// On-device settings (persisted; override the provisioned defaults).
typedef struct {
    uint8_t version;
    uint8_t clock_24h;
    uint8_t flip_gesture;
    uint8_t volume;  // app_volume_t
    uint8_t auto_rotate;
    uint8_t peers;   // chime softly when another puck's alarm goes off
    uint8_t brightness;  // app_brightness_t (version 2; was reserved, zero, in version 1)
    uint8_t reserved[1];
} app_settings_t;

// Settings rows, in the order they are listed on screen.
typedef enum {
    APP_SET_VOLUME,
    APP_SET_BRIGHTNESS,
    APP_SET_QUICK,       // opens the QUICK SET editor (the screen handles it; no value to cycle)
    APP_SET_CLOCK_24H,
    APP_SET_FLIP,
    APP_SET_AUTO_ROTATE,
    APP_SET_PEERS,
    APP_SET_UPDATE,      // opens the FIRMWARE UPDATE page (app_update_open)
    APP_SET_COUNT,
} app_setting_t;

// QUICK SET tiles: whole minutes, kept in ascending order, saved on the puck.
#define APP_QUICK_COUNT 8
#define APP_QUICK_MAX_MIN 120

// Everything the screen needs to draw one frame.
typedef struct {
    kt_state_t state;
    uint32_t run_id;          // changes on a new run or snooze, including two key events in one tick
    int32_t display_s;        // remaining (RUNNING/PAUSED), dial value (SETTING)
    int32_t ready_s;          // value shown on the ready screen
    int32_t progress_pm;      // 0..1000 elapsed
    int32_t last_s;
    bool ready_valid;         // false: hide "ready at"
    int ready_hour, ready_min;
    int32_t paused_s;         // PAUSED: for how long (since the pause, or since a restart)
    bool resume_valid;        // PAUSED, clock set: when it would be ready if resumed now
    int resume_hour, resume_min;
    int32_t overdue_s;        // ALARMING: seconds since zero
    bool clock_24h;
    bool dock_face;           // idle on the dock: show the dim face
    bool screen_off;          // display is off: touch only wakes
    bool missed_valid;        // an alarm rang out unanswered (idle only): show "rang at"
    int missed_hour, missed_min;
    bool save_failed;         // reset recovery is degraded until a retry succeeds
    bool low_battery;         // off the dock and under APP_LOW_BATTERY_PCT
    bool battery_empty;       // about to switch off: say so
    bool wake_only;           // screen is on only for another puck's banner: touch and PWR just wake
    bool settings_open;
    app_settings_t settings;
    bool update_open;         // Settings > FIRMWARE UPDATE
    hal_update_status_t update;
    bool time_valid;
    int peer_id;              // another puck alarming: its id (banner), else 0
    uint32_t peer_accent;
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
// Any other touch the screen handles itself (scrolling a list): counts as interaction.
void app_touch(void);
// Start the time shown on the ready screen.
void app_start_ready(void);
// The add-time picker is open and being touched: counts as interaction. Over a ringing
// alarm it also silences the chime, for APP_ALARM_HUSH_MS after the last call.
void app_picker_touch(void);
// The picker closed without adding time: a hushed alarm rings again at once.
void app_picker_done(void);

// Settings screen.
void app_settings_open(void);
void app_settings_close(void);
void app_settings_cycle(app_setting_t which);  // toggle / next value; volume plays a preview
const char *app_setting_label(app_setting_t which);
const char *app_setting_value(app_setting_t which);

// Settings > FIRMWARE UPDATE: start or stop serving the upload page. Closing is refused while
// an upload is being written or the puck is about to restart.
void app_update_open(void);
void app_update_close(void);

// QUICK SET times, minutes, ascending.
int app_quick_min(int index);
// Change one tile and save. The tiles re-sort; returns where the new time landed.
int app_quick_set(int index, int minutes);
void app_quick_reset(void);  // back to 4 8 10 15 20 30 45 60

const kt_timer_t *app_timer(void);
int32_t app_ready_s(void);

#ifdef __cplusplus
}
#endif
