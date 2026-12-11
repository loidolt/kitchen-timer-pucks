// Hardware abstraction used by the UI and app logic.
//
// Two implementations: firmware/app (ESP32-S3 board) and sim/ (SDL desktop simulator).
// Display drawing and touch go through LVGL directly; LVGL is itself the abstraction
// there. Everything else the UI needs from the device goes through this header.
//
// All functions are called from the UI thread (the LVGL task) unless noted.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kt/chime.h"

#ifdef __cplusplus
extern "C" {
#endif

// ---- Time -------------------------------------------------------------------------

// Wall-clock UTC milliseconds since the Unix epoch. The timer core's only clock.
int64_t hal_now_ms(void);

// False until the clock is known good (RTC valid or SNTP synced). The UI hides
// "ready at" while false.
bool hal_time_valid(void);

// Hold the RTC before persisting a rebased snapshot. Finish every attempt,
// stepping wall time only if the hold and snapshot commit both succeeded.
bool hal_clock_hold(int64_t delta_ms);
bool hal_clock_finish(int64_t delta_ms, bool snapshot_committed);

// Local time-of-day for a UTC instant (applies the configured time zone and DST).
void hal_local_hm(int64_t utc_ms, int *hour, int *minute);

// ---- Input events -----------------------------------------------------------------

typedef enum {
    HAL_IN_NONE = 0,
    HAL_IN_PWR_SHORT,     // primary button, short press
    HAL_IN_PWR_LONG,      // primary button, held ~1.5 s
    HAL_IN_BOOT_SHORT,    // secondary button
    HAL_IN_BOOT_LONG,
    HAL_IN_DOCKED,        // VBUS appeared
    HAL_IN_UNDOCKED,      // VBUS went away
    HAL_IN_MOTION,        // puck moved (picked up, nudged)
    HAL_IN_FACE_DOWN,     // lying screen-down (flip gesture)
    HAL_IN_FACE_UP,
    HAL_IN_ROTATION,      // arg = hal_rotation_t the UI should use
    HAL_IN_TIME_JUMP,     // proposed wall clock correction, arg = signed milliseconds
    HAL_IN_BATTERY,       // battery/charge status changed; re-read hal_power_get()
    HAL_IN_PEER,          // another puck: arg = +id alarm going, -id alarm stopped
} hal_input_type_t;

typedef struct {
    hal_input_type_t type;
    int64_t arg;
    int64_t at_ms;        // wall time of detection in the current epoch, or zero for immediate
} hal_input_t;

// Run periodic board work once per controller tick, outside queue draining.
void hal_service(void);

// Returns false when the queue is empty.
bool hal_input_poll(hal_input_t *out);

// ---- Power ------------------------------------------------------------------------

typedef struct {
    bool valid;          // successful PMIC status read
    bool vbus;           // on the dock / USB
    bool charger_fault;  // charger configuration unverified or PMIC unavailable
    bool charging;
    bool charge_done;
    bool battery_present;
    int battery_pct;     // 0..100, -1 if unknown
    int battery_mv;
} hal_power_t;

void hal_power_get(hal_power_t *out);

// What the app is doing, so the board can choose sleep depth and polling rate.
typedef enum {
    HAL_ACT_ACTIVE,    // user interacting or alarm sounding: full rate
    HAL_ACT_RUNNING,   // timer running, nobody touching: 1 Hz redraw, light sleep
    HAL_ACT_IDLE,      // nothing running: slow polling, screen may be off
} hal_activity_t;

void hal_set_activity(hal_activity_t a);

// Turn the whole puck off (AXP2101). Never called while a timer is running or alarming.
bool hal_power_off(void);

// ---- Display ----------------------------------------------------------------------

typedef enum { HAL_ROT_0 = 0, HAL_ROT_180 = 2 } hal_rotation_t;

void hal_display_set_brightness(int pct);  // 0..100
void hal_display_set_on(bool on);          // off: panel asleep; touch may not wake it (PWR, motion do)

// ---- Audio ------------------------------------------------------------------------

// A note: freq_hz (0 = rest) and dur_ms until the next note. Bells ring past it.
typedef kt_note_t hal_note_t;

// Play a note sequence at volume 0..100, replacing whatever is playing. The pattern is
// copied. Called from the UI thread; playback runs elsewhere.
void hal_audio_play(const hal_note_t *notes, size_t count, int volume);
void hal_audio_stop(void);

// ---- Persistence ------------------------------------------------------------------

bool hal_persist_load(const char *key, void *buf, size_t len);
bool hal_persist_save(const char *key, const void *buf, size_t len);

// ---- Per-puck identity (provisioned into NVS) -------------------------------------

typedef struct {
    uint8_t id;             // 1..4, shown on screen
    uint32_t accent_rgb;    // 0xRRGGBB
    uint8_t chime;          // index of this puck's chime pattern
    bool clock_24h;
    bool flip_gesture;      // flip face-down to pause/dismiss (off by default)
    bool auto_rotate;       // flip the screen when held upside down
} hal_puck_config_t;

// Provisioned defaults. The on-device settings screen overrides some of them (app.c).
const hal_puck_config_t *hal_puck_config(void);

void hal_set_auto_rotate(bool on);

// ---- Firmware update (Settings > FIRMWARE UPDATE) ---------------------------------
// The puck joins Wi-Fi and serves a one-page upload form. The page asks for the code shown
// on screen. The upload goes into the app slot not running; once it is written and checked
// the puck restarts into it. The new firmware runs on trial: if it does not confirm itself
// (about 20 s after boot) the bootloader goes back to the old one.

typedef enum {
    HAL_UPDATE_OFF = 0,
    HAL_UPDATE_JOINING,     // connecting to Wi-Fi
    HAL_UPDATE_WAITING,     // page up at http://<address>/, waiting for an upload
    HAL_UPDATE_RECEIVING,   // writing the upload, `percent` done
    HAL_UPDATE_RESTARTING,  // written and checked: the puck restarts in a moment
    HAL_UPDATE_FAILED,      // `message` says why; stop and start again to retry
} hal_update_phase_t;

typedef struct {
    hal_update_phase_t phase;
    int percent;         // RECEIVING: 0..100
    char address[24];    // WAITING and later: the puck's IP address
    char code[8];        // digits the upload page asks for (new on every start)
    char version[32];    // firmware running now
    char message[40];    // FAILED: why, in capitals for the screen; else a short note or ""
} hal_update_status_t;

// Start joining Wi-Fi and serving the page. False if it cannot even start (no Wi-Fi
// provisioned); the status then says why.
bool hal_update_start(void);
// Stop serving and leave Wi-Fi. Does nothing while RECEIVING or RESTARTING.
void hal_update_stop(void);
void hal_update_get(hal_update_status_t *out);

// ---- Other pucks (phase 2 alarm sync, never needed for core function) -------------

typedef struct {
    uint32_t accent_rgb;
    uint8_t chime;
} hal_peer_t;

// Tell the other pucks this puck's alarm is going (true) or stopped (false). The app
// repeats `true` every few seconds while alarming so late listeners catch up.
void hal_peer_announce(bool alarming);
// Listen for other pucks' alarms (the device only listens while docked).
void hal_peer_listen(bool on);
// Colour and chime from the last message of puck `id`; false if never heard.
bool hal_peer_get(int id, hal_peer_t *out);

#ifdef __cplusplus
}
#endif
