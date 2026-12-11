// Fake HAL for the desktop simulator.

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include <SDL2/SDL.h>

#include "app.h"
#include "kt/chime.h"
#include "hal.h"
#include "sim.h"

// ---- state ------------------------------------------------------------------------

static sim_options_t s_opt;
static lv_display_t *s_disp;
static hal_puck_config_t s_cfg;

static int64_t s_epoch_ms;     // wall clock at virtual time 0
static int64_t s_virtual_ms;   // advances with real time x speed (or explicitly)
static int64_t s_lv_ms;        // LVGL tick (headless: virtual, unscaled)
static uint64_t s_last_real_ms;
static int s_speed = 1;

static bool s_docked;
static bool s_save_fail, s_rtc_write_fail, s_rtc_hold_fail, s_rtc_stopped;
static bool s_face_down;
static bool s_rot180;
static double s_battery = 82.0;  // percent
static bool s_battery_known = true, s_clock_valid = true;

static int s_brightness = 100;
static bool s_display_on = true;
static lv_obj_t *s_overlay;
static hal_activity_t s_activity = HAL_ACT_ACTIVE;
static int s_power_offs;
static int s_announces;
static int s_last_chime = -1;
static bool s_peer_listen, s_peer_alarm[5], s_auto_rotate;
static hal_peer_t s_peer_info[5];

static SDL_AudioDeviceID s_audio;

#define QLEN 32
static hal_input_t s_queue[QLEN];
static int s_qhead, s_qtail;

static void push(hal_input_type_t type, int64_t arg)
{
    const int next = (s_qtail + 1) % QLEN;
    if (next == s_qhead) return;  // full: drop, like the board would
    s_queue[s_qtail] = (hal_input_t){type, arg, s_virtual_ms};
    s_qtail = next;
}

static uint64_t real_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static void battery_step(int64_t dt_ms)
{
    // Rough model: ~4 h on battery, ~2 h to charge at 100 mA.
    const double per_ms = s_docked ? 100.0 / (2 * 3600e3) : -100.0 / (4 * 3600e3);
    const double before = s_battery;
    s_battery += per_ms * (double)dt_ms;
    if (s_battery > 100) s_battery = 100;
    if (s_battery < 0) s_battery = 0;
    if ((int)before != (int)s_battery) push(HAL_IN_BATTERY, 0);
}

// ---- sim control ------------------------------------------------------------------

static const uint32_t k_accents[4] = {0xFF6A12, 0x8BD5EE, 0xAE96D4, 0x3F8E43};

void sim_init(const sim_options_t *opt, lv_display_t *disp)
{
    s_opt = *opt;
    s_disp = disp;
    if (s_opt.puck_id < 1 || s_opt.puck_id > 4) s_opt.puck_id = 1;
    s_cfg = (hal_puck_config_t){
        .id = (uint8_t)s_opt.puck_id,
        .accent_rgb = k_accents[s_opt.puck_id - 1],
        .chime = (uint8_t)(s_opt.puck_id - 1),
        .clock_24h = false,
        .flip_gesture = false,
    };

    mkdir(s_opt.state_dir, 0755);
    if (s_opt.fresh) {
        char path[512];
        snprintf(path, sizeof path, "%s/timer.bin", s_opt.state_dir);
        remove(path);
        snprintf(path, sizeof path, "%s/settings.bin", s_opt.state_dir);
        remove(path);
        snprintf(path, sizeof path, "%s/quick.bin", s_opt.state_dir);
        remove(path);
    }

    if (s_opt.headless) {
        // Deterministic: 2026-12-24 17:30:00 UTC, shown in UTC.
        setenv("TZ", "UTC0", 1);
        tzset();
        s_epoch_ms = 1798133400000LL;
    } else {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        s_epoch_ms = (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
        SDL_AudioSpec want = {.freq = 16000, .format = AUDIO_S16SYS, .channels = 1, .samples = 512};
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) s_audio = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
        if (s_audio) SDL_PauseAudioDevice(s_audio, 0);
    }
    s_last_real_ms = real_ms();
}

void sim_update_realtime(void)
{
    const uint64_t now = real_ms();
    const int64_t dt = (int64_t)(now - s_last_real_ms);
    s_last_real_ms = now;
    s_lv_ms += dt;
    s_virtual_ms += dt * s_speed;
    battery_step(dt * s_speed);
}

void sim_advance_ms(int64_t ms)
{
    s_lv_ms += ms;
    s_virtual_ms += ms;
    battery_step(ms);
}

uint32_t sim_lv_tick(void)
{
    return (uint32_t)s_lv_ms;
}

int sim_speed(void)
{
    return s_speed;
}

static void overlay_apply(void);

static void set_docked(bool docked)
{
    if (docked == s_docked) return;
    s_docked = docked;
    push(docked ? HAL_IN_DOCKED : HAL_IN_UNDOCKED, 0);
    push(HAL_IN_BATTERY, 0);
}

bool sim_control(const char *n)
{
    if (!strcmp(n, "pwr")) push(HAL_IN_PWR_SHORT, 0);
    else if (!strcmp(n, "pwr_long")) push(HAL_IN_PWR_LONG, 0);
    else if (!strcmp(n, "boot")) push(HAL_IN_BOOT_SHORT, 0);
    else if (!strcmp(n, "boot_long")) push(HAL_IN_BOOT_LONG, 0);
    else if (!strcmp(n, "dock")) set_docked(true);
    else if (!strcmp(n, "undock")) set_docked(false);
    else if (!strcmp(n, "dock_toggle")) set_docked(!s_docked);
    else if (!strcmp(n, "motion")) push(HAL_IN_MOTION, 0);
    else if (!strcmp(n, "face_down") || (!strcmp(n, "flip") && !s_face_down)) {
        s_face_down = true;
        push(HAL_IN_FACE_DOWN, 0);
    } else if (!strcmp(n, "face_up") || !strcmp(n, "flip")) {
        s_face_down = false;
        push(HAL_IN_FACE_UP, 0);
    } else if (!strcmp(n, "rotate")) {
        if (!s_auto_rotate) return true;
        s_rot180 = !s_rot180;
        if (s_disp) lv_display_set_rotation(s_disp, s_rot180 ? LV_DISPLAY_ROTATION_180 : LV_DISPLAY_ROTATION_0);
        push(HAL_IN_ROTATION, s_rot180 ? HAL_ROT_180 : HAL_ROT_0);
    } else if (!strcmp(n, "jump")) {
        // The controller applies this proposal after committing the rebased snapshot.
        push(HAL_IN_TIME_JUMP, 60000);
    } else if (!strcmp(n, "jump_back")) {
        push(HAL_IN_TIME_JUMP, -60000);
    } else if (!strcmp(n, "jump_first")) {
        // First sync of a clock that sat at 1970: decades forward.
        push(HAL_IN_TIME_JUMP, s_clock_valid ? 1700000000000LL : 1798133400000LL - s_epoch_ms);
    } else if (!strcmp(n, "jump_900ms")) {
        push(HAL_IN_TIME_JUMP, 900);
    } else if (!strcmp(n, "storage_fail") || !strcmp(n, "storage_ok")) {
        s_save_fail = !strcmp(n, "storage_fail");
    } else if (!strcmp(n, "rtc_write_fail") || !strcmp(n, "rtc_write_ok")) {
        s_rtc_write_fail = !strcmp(n, "rtc_write_fail");
    } else if (!strcmp(n, "rtc_hold_fail") || !strcmp(n, "rtc_hold_ok")) {
        s_rtc_hold_fail = !strcmp(n, "rtc_hold_fail");
    } else if (!strcmp(n, "reset") || !strcmp(n, "reset_clock_lost")) {
        // Brownout / watchdog reset: drop RAM state, keep "flash" and the RTC.
        printf("[sim] reset\n");
        s_qhead = s_qtail = 0;
        app_deinit();
        if (s_rtc_stopped || !strcmp(n, "reset_clock_lost")) {
            s_clock_valid = false;
            s_epoch_ms = 1000 - s_virtual_ms;  // boot near 1970 without a valid RTC
        }
        s_display_on = true;
        s_brightness = 100;
        if (s_overlay) overlay_apply();
        app_init();
    } else if (!strncmp(n, "peer_alarm", 10) || !strncmp(n, "peer_stop", 9) || !strcmp(n, "peer_toggle")) {
        // Fake another puck: peer_alarm3 / peer_stop3 (default 2); messages only arrive
        // while listening, as on the device.
        const bool toggle = !strcmp(n, "peer_toggle");
        const char *num = n + (n[5] == 'a' ? 10 : 9);
        const int id = toggle ? 2 : (*num ? atoi(num) : 2);
        if (id < 1 || id > 4) return false;
        const bool on = toggle ? !s_peer_alarm[id] : n[5] == 'a';
        s_peer_alarm[id] = on;
        s_peer_info[id] = (hal_peer_t){.accent_rgb = k_accents[id - 1], .chime = (uint8_t)(id - 1)};
        if (s_docked && s_peer_listen) push(HAL_IN_PEER, on ? id : -id);
        else printf("[sim] peer %d message ignored: not listening\n", id);
    } else if (!strcmp(n, "clock_unset") || !strcmp(n, "clock_set")) {
        s_clock_valid = !strcmp(n, "clock_set");
        s_rtc_stopped = !s_clock_valid;
    } else if (!strcmp(n, "battery_unknown")) {
        s_battery_known = false;
        push(HAL_IN_BATTERY, 0);
    } else if (!strcmp(n, "battery_low")) {
        s_battery_known = true;
        s_battery = 4;  // 3336 mV in the sim's model: below the critical level
        push(HAL_IN_BATTERY, 0);
    } else if (!strcmp(n, "battery_ok")) {
        s_battery_known = true;
        s_battery = 80;
        push(HAL_IN_BATTERY, 0);
    } else if (!strcmp(n, "faster")) {
        if (s_speed < 256) s_speed *= 4;
    } else if (!strcmp(n, "slower")) {
        if (s_speed > 1) s_speed /= 4;
    } else if (!strcmp(n, "realtime")) {
        s_speed = 1;
    } else {
        return false;
    }
    return true;
}

void sim_status(char *buf, size_t n)
{
    const kt_timer_t *t = app_timer();
    snprintf(buf, n, "Puck %d | %s | %dx | %s | batt %d%% | screen %s %d%% | act %d", s_cfg.id,
             kt_state_name(t->state), s_speed, s_docked ? "DOCKED" : "off dock", (int)s_battery,
             s_display_on ? "on" : "OFF", s_brightness, (int)s_activity);
}

void sim_print_help(void)
{
    printf("\nPuck simulator keys:\n"
           "  space  PWR short        L  PWR long (1.5 s)\n"
           "  B      BOOT short       N  BOOT long\n"
           "  D      dock / undock    M  motion (pickup)\n"
           "  F      flip face down/up R  rotate 180\n"
           "  J      clock jump +60 s (SNTP correction)\n"
           "  P      puck 2's alarm on / off (alarm sync)\n"
           "  N      BOOT long: settings (on the ready screen)\n"
           "  X      reset (brownout): restores from saved state\n"
           "  ] [ 0  time faster x4 / slower / real time\n"
           "  H      this help\n"
           "Mouse = finger.\n\n");
}

// ---- HAL: time --------------------------------------------------------------------

int64_t hal_now_ms(void)
{
    return s_epoch_ms + s_virtual_ms;
}

bool hal_time_valid(void)
{
    return s_clock_valid;
}

bool hal_clock_hold(int64_t delta_ms)
{
    (void)delta_ms;
    if (s_rtc_hold_fail) return false;
    s_rtc_stopped = true;
    return true;
}

bool hal_clock_finish(int64_t delta_ms, bool snapshot_committed)
{
    if (!snapshot_committed) return false;
    s_epoch_ms += delta_ms;
    s_clock_valid = true;
    if (!s_rtc_write_fail) s_rtc_stopped = false;
    return true;
}

void hal_local_hm(int64_t utc_ms, int *hour, int *minute)
{
    const time_t t = (time_t)(utc_ms / 1000);
    struct tm tm;
    localtime_r(&t, &tm);
    *hour = tm.tm_hour;
    *minute = tm.tm_min;
}

// ---- HAL: input -------------------------------------------------------------------

void hal_service(void)
{
    // Simulated peripherals advance with virtual time.
}

bool hal_input_poll(hal_input_t *out)
{
    if (s_qhead == s_qtail) return false;
    *out = s_queue[s_qhead];
    s_qhead = (s_qhead + 1) % QLEN;
    out->at_ms += s_epoch_ms;
    return true;
}

// ---- HAL: power -------------------------------------------------------------------

void hal_power_get(hal_power_t *out)
{
    *out = (hal_power_t){
        .valid = true,
        .vbus = s_docked,
        .charging = s_docked && s_battery < 100,
        .charge_done = s_docked && s_battery >= 100,
        .battery_present = true,
        .battery_pct = s_battery_known ? (int)s_battery : -1,
        .battery_mv = 3300 + (int)(s_battery * 9),
    };
}

void hal_set_activity(hal_activity_t a)
{
    s_activity = a;
}

bool hal_power_off(void)
{
    s_power_offs++;
    printf("[sim] power off requested\n");
    return true;
}

int sim_announce_count(void)
{
    return s_announces;
}

int sim_power_off_count(void)
{
    return s_power_offs;
}

// ---- HAL: display -----------------------------------------------------------------

static void overlay_apply(void)
{
    if (!s_overlay) {
        s_overlay = lv_obj_create(lv_layer_sys());
        lv_obj_remove_style_all(s_overlay);
        lv_obj_set_size(s_overlay, lv_pct(100), lv_pct(100));
        lv_obj_set_style_bg_color(s_overlay, lv_color_black(), 0);
        lv_obj_set_clickable(s_overlay, false);
    }
    // AMOLED brightness: emulate by darkening everything.
    const int opa = s_display_on ? (100 - s_brightness) * 255 / 100 : 255;
    lv_obj_set_style_bg_opa(s_overlay, (lv_opa_t)opa, 0);
}

int sim_brightness(void)
{
    return s_brightness;
}

void hal_display_set_brightness(int pct)
{
    s_brightness = pct < 0 ? 0 : pct > 100 ? 100 : pct;
    overlay_apply();
}

void hal_display_set_on(bool on)
{
    s_display_on = on;
    overlay_apply();
}

// ---- HAL: audio -------------------------------------------------------------------

#define SR 16000

void hal_audio_play(const hal_note_t *notes, size_t count, int volume)
{
    printf("[sim] chime: %zu notes, volume %d\n", count, volume);
    s_last_chime = -1;
    for (unsigned id = 0; id < KT_CHIME_COUNT; id++) {
        const kt_chime_t *c = kt_chime(id);
        if (count >= c->count && !memcmp(notes, c->notes, c->count * sizeof(*notes))) s_last_chime = (int)id;
    }
    if (!s_audio) return;
    // Same synth as the firmware (core/src/chime.c), so what you hear is what she hears.
    const uint32_t ms = kt_synth_length_ms(notes, count);
    const size_t total = (size_t)ms * SR / 1000 + SR / 10;
    int16_t *pcm = calloc(total, sizeof(int16_t));
    if (!pcm) return;
    static kt_synth_t synth;
    kt_synth_start(&synth, notes, count, SR, volume);
    const size_t got = kt_synth_render(&synth, pcm, total);
    SDL_ClearQueuedAudio(s_audio);
    SDL_QueueAudio(s_audio, pcm, (Uint32)(got * sizeof(int16_t)));
    free(pcm);
}

int sim_last_chime(void)
{
    return s_last_chime;
}

void hal_audio_stop(void)
{
    s_last_chime = -1;
    if (s_audio) SDL_ClearQueuedAudio(s_audio);
}

// ---- HAL: persistence -------------------------------------------------------------

static void key_path(const char *key, char *buf, size_t n)
{
    snprintf(buf, n, "%s/%s.bin", s_opt.state_dir, key);
}

bool hal_persist_load(const char *key, void *buf, size_t len)
{
    char path[512];
    key_path(key, path, sizeof path);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    const bool ok = fread(buf, 1, len, f) == len;
    fclose(f);
    return ok;
}

bool hal_persist_save(const char *key, const void *buf, size_t len)
{
    char path[512];
    key_path(key, path, sizeof path);
    if (s_save_fail) return false;
    char tmp[520];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        fprintf(stderr, "[sim] save %s: %s\n", path, strerror(errno));
        return false;
    }
    const bool written = fwrite(buf, 1, len, f) == len;
    const bool closed = fclose(f) == 0;
    if (written && closed && rename(tmp, path) == 0) return true;
    remove(tmp);
    return false;
}

// ---- HAL: other pucks -------------------------------------------------------------

void hal_peer_announce(bool alarming)
{
    s_announces++;
    printf("[sim] announce: alarm %s\n", alarming ? "going" : "stopped");
}

void hal_peer_listen(bool on)
{
    s_peer_listen = on;
}

bool hal_peer_get(int id, hal_peer_t *out)
{
    if (id < 1 || id > 4 || !s_peer_info[id].accent_rgb) return false;
    *out = s_peer_info[id];
    return true;
}

void hal_set_auto_rotate(bool on)
{
    s_auto_rotate = on;
    if (!on && s_rot180) {
        s_rot180 = false;
        if (s_disp) lv_display_set_rotation(s_disp, LV_DISPLAY_ROTATION_0);
    }
}

// ---- HAL: firmware update ---------------------------------------------------------
// No network: joins after a moment and waits forever, so the page can be looked at.

static hal_update_status_t s_update;
static int64_t s_update_since_ms;

bool hal_update_start(void)
{
    if (s_update.phase != HAL_UPDATE_OFF) return true;
    memset(&s_update, 0, sizeof s_update);
    s_update.phase = HAL_UPDATE_JOINING;
    snprintf(s_update.code, sizeof s_update.code, "%04d", rand() % 10000);
    snprintf(s_update.version, sizeof s_update.version, "sim");
    s_update_since_ms = s_virtual_ms;
    printf("[sim] firmware update: joining Wi-Fi, code %s\n", s_update.code);
    return true;
}

void hal_update_stop(void)
{
    if (s_update.phase == HAL_UPDATE_RECEIVING || s_update.phase == HAL_UPDATE_RESTARTING) return;
    if (s_update.phase != HAL_UPDATE_OFF) printf("[sim] firmware update: stopped\n");
    memset(&s_update, 0, sizeof s_update);
}

void hal_update_get(hal_update_status_t *out)
{
    if (s_update.phase == HAL_UPDATE_JOINING && s_virtual_ms - s_update_since_ms >= 1500) {
        s_update.phase = HAL_UPDATE_WAITING;
        snprintf(s_update.address, sizeof s_update.address, "192.168.1.42");
    }
    *out = s_update;
}

// ---- HAL: identity ----------------------------------------------------------------

const hal_puck_config_t *hal_puck_config(void)
{
    return &s_cfg;
}
