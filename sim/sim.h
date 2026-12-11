// Simulator controls on top of the fake HAL.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"
#include "lvgl.h"

typedef struct {
    int puck_id;            // 1..4
    const char *state_dir;  // where persisted state lives
    bool headless;          // virtual time, no SDL audio
    bool fresh;             // wipe persisted state at start
} sim_options_t;

void sim_init(const sim_options_t *opt, lv_display_t *disp);

// Advance time. Interactive: call every loop (real time x speed). Headless: explicit.
void sim_update_realtime(void);
void sim_advance_ms(int64_t ms);
uint32_t sim_lv_tick(void);  // for lv_tick_set_cb

// Named controls, shared by the keyboard and the headless script:
// pwr pwr_long boot boot_long dock undock dock_toggle motion face_down face_up flip
// rotate jump jump_back jump_first reset faster slower realtime battery_low battery_ok
// battery_unknown clock_unset clock_set
// peer_alarmN peer_stopN peer_toggle (another puck's alarm, N = 1..4)
bool sim_control(const char *name);

int sim_speed(void);
int sim_power_off_count(void);  // hal_power_off() calls so far
int sim_brightness(void);       // last hal_display_set_brightness(), 0..100
int sim_announce_count(void);  // hal_peer_announce() calls so far
int sim_last_chime(void);      // most recent factory chime, -1 after a stop or cue
void sim_status(char *buf, size_t n);
void sim_print_help(void);
