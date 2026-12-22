// hal.h on the real puck: board component + NVS + system time + power management.
// Everything here runs on the LVGL task (the app controller's timer) unless noted.

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "board.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "fw_update.h"
#include "hal.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "net_time.h"
#include "radio.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "hal";

static bool s_time_valid;
static hal_puck_config_t s_cfg;
static bool s_auto_rotate;
static hal_activity_t s_activity = HAL_ACT_ACTIVE;
static hal_power_t s_power;
static int64_t s_power_read_us;
static nvs_handle_t s_nvs;

// Motion / orientation from polled accelerometer samples (IMU INT1 can't wake us).
static float s_gx, s_gy, s_gz;
static int64_t s_imu_read_us, s_last_motion_us;
static bool s_face_down, s_imu_primed, s_flipped;
static int64_t s_face_down_since_us = -1;
static esp_reset_reason_t s_reset_reason;
static int64_t s_max_key_age_us;

#define FLIP_DWELL_US (700 * 1000)  // face down this long before it counts

#define IMU_PERIOD_US (100 * 1000)
#define MOTION_G 0.12f
#define MOTION_REPORT_US (500 * 1000)
#define POWER_PERIOD_US (2 * 1000 * 1000)

static const uint32_t k_default_accents[4] = {0xFF6A12, 0x8BD5EE, 0xAE96D4, 0x3F8E43};

// ---- power management -------------------------------------------------------------
// Light sleep whenever nothing needs the CPU awake. It is blocked while docked (USB
// console, Wi-Fi, power is free), while someone is using the puck, during a time sync,
// and while the screen is on. Drivers (SPI display, I2C, I2S) hold their own locks during
// transfers.
//
// Why "while the screen is on": the touch controller reports through an edge interrupt on
// GPIO21 (BSP + esp_lvgl_port event mode). Asleep, the edge is not seen, and waking on the
// pin does not help: gpio_wakeup_enable() replaces the edge interrupt with a level one,
// and the INT pulse is over before the chip is back up. So with the screen on the CPU
// stays awake (the clock still drops to 40 MHz) and touch behaves as without power
// management. With the screen off, touch may not wake the puck; PWR and picking it up do.
// To revisit on hardware if the running-screen current is too high.

static esp_pm_lock_handle_t s_lock_awake, s_lock_fast;
static bool s_awake_held, s_fast_held;
static bool s_display_on = true;

static void pm_init(void)
{
#if CONFIG_PM_ENABLE
    const esp_pm_config_t pm = {.max_freq_mhz = 240, .min_freq_mhz = 40, .light_sleep_enable = true};
    esp_err_t err = esp_pm_configure(&pm);
    if (err != ESP_OK) ESP_LOGE(TAG, "esp_pm_configure: %s", esp_err_to_name(err));
    esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "puck_awake", &s_lock_awake);
    esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "puck_fast", &s_lock_fast);
#endif
}

static void hold(esp_pm_lock_handle_t lock, bool *held, bool want)
{
    if (!lock || *held == want) return;
    esp_err_t err = want ? esp_pm_lock_acquire(lock) : esp_pm_lock_release(lock);
    if (err == ESP_OK) *held = want;
    else ESP_LOGE(TAG, "power-management lock: %s", esp_err_to_name(err));
}

static void pm_update(void)
{
    const bool active = s_activity == HAL_ACT_ACTIVE;
    hold(s_lock_awake, &s_awake_held, active || s_display_on || s_power.vbus || net_time_busy() || fw_update_active());
    hold(s_lock_fast, &s_fast_held, active);
}

// ---- battery log (for measuring runtime: docs/power.md) ---------------------------
// While off the dock, one sample every 5 min goes to NVS. On docking (and at boot) the
// last session is printed to the serial console as BATLOG lines. A session starts when
// the puck leaves the dock. Booting off the dock (PWR after the idle power-off) carries
// the stored session on, so the log survives until the puck is docked and read; time
// spent switched off is not counted in the minutes.

typedef struct {
    uint16_t minute;  // since the puck left the dock
    uint16_t mv;
    uint8_t pct;
    uint8_t activity;
    uint16_t reserved;
} blog_entry_t;

#define BLOG_MAX 96  // 8 h
#define BLOG_EVERY_US (5LL * 60 * 1000000)

static blog_entry_t s_blog[BLOG_MAX];
static uint16_t s_blog_n;
static int64_t s_session_start_us, s_next_blog_us;
static bool s_session_active;
static uint16_t s_session_offset_min;
static bool s_blog_docked_seen;  // on the dock at least once since boot

static void blog_save(void)
{
    if (!s_nvs) return;
    if (!hal_persist_save("blog", s_blog, s_blog_n * sizeof(blog_entry_t))) ESP_LOGW(TAG, "battery log save failed");
}

// Last abnormal reset (brownout, panic, watchdog) and how many there have been in total.
// Printed with the battery log.
typedef struct {
    uint8_t reason, count;
} reset_log_t;

static void reset_log_boot(void)
{
    s_reset_reason = esp_reset_reason();
    const bool abnormal = s_reset_reason == ESP_RST_BROWNOUT || s_reset_reason == ESP_RST_PANIC ||
                          s_reset_reason == ESP_RST_INT_WDT || s_reset_reason == ESP_RST_TASK_WDT ||
                          s_reset_reason == ESP_RST_WDT;
    if (!abnormal) return;
    ESP_LOGW(TAG, "abnormal reset, reason %d%s", (int)s_reset_reason, s_reset_reason == ESP_RST_BROWNOUT ? " (brownout)" : "");
    reset_log_t r = {0};
    hal_persist_load("rst", &r, sizeof r);
    r.reason = (uint8_t)s_reset_reason;
    if (r.count < 255) r.count++;
    hal_persist_save("rst", &r, sizeof r);
}

static void blog_dump(void)
{
    reset_log_t r;
    if (hal_persist_load("rst", &r, sizeof r) && r.count) {
        ESP_LOGW(TAG, "RESETLOG %u abnormal resets, last reason %u (9 = brownout, 4 = panic)", r.count, r.reason);
    }
    size_t len = sizeof s_blog;
    if (!s_nvs || nvs_get_blob(s_nvs, "blog", s_blog, &len) != ESP_OK) return;
    const int n = (int)(len / sizeof(blog_entry_t));
    s_blog_n = (uint16_t)n;  // RAM copy now matches flash
    ESP_LOGI(TAG, "BATLOG begin (%d samples, minute,mV,pct,activity)", n);
    for (int i = 0; i < n; i++) {
        ESP_LOGI(TAG, "BATLOG %u,%u,%u,%u", s_blog[i].minute, s_blog[i].mv, s_blog[i].pct, s_blog[i].activity);
    }
    ESP_LOGI(TAG, "BATLOG end");
}

static void blog_tick(void)
{
    const int64_t now = esp_timer_get_time();
    if (!s_power.valid) return;
    if (s_power.vbus) {
        s_blog_docked_seen = true;
        s_session_active = false;
        return;
    }
    if (!s_session_active) {
        s_session_active = true;
        s_session_start_us = now;
        if (s_blog_docked_seen) s_blog_n = 0;
        s_session_offset_min = s_blog_n ? s_blog[s_blog_n - 1].minute : 0;
        s_next_blog_us = s_blog_n ? now + BLOG_EVERY_US : now;
    }
    if (now < s_next_blog_us || s_blog_n >= BLOG_MAX) return;
    s_next_blog_us = now + BLOG_EVERY_US;
    s_blog[s_blog_n++] = (blog_entry_t){
        .minute = (uint16_t)(s_session_offset_min + (now - s_session_start_us) / 60000000),
        .mv = (uint16_t)s_power.battery_mv,
        .pct = (uint8_t)(s_power.battery_pct < 0 ? 255 : s_power.battery_pct),
        .activity = (uint8_t)s_activity,
    };
    blog_save();
}

// ---- init (called from app_main before the UI starts) ------------------------------

static void load_puck_config(void)
{
    s_cfg = (hal_puck_config_t){.id = 1, .accent_rgb = k_default_accents[0], .chime = 0};
    char tz[64] = "UTC0", ssid[33] = "", pass[64] = "";

    // Identity lives in its own NVS partition so re-provisioning (tools/provision.py)
    // never touches timer state. Missing values fall back to puck 1 defaults.
    if (nvs_flash_init_partition("puck") == ESP_OK) {
        nvs_handle_t h;
        if (nvs_open_from_partition("puck", "puck", NVS_READONLY, &h) == ESP_OK) {
            uint8_t u8;
            uint32_t u32;
            size_t len;
            if (nvs_get_u8(h, "id", &u8) == ESP_OK && u8 >= 1 && u8 <= 4) {
                s_cfg.id = u8;
                s_cfg.accent_rgb = k_default_accents[u8 - 1];
                s_cfg.chime = (uint8_t)(u8 - 1);
            }
            if (nvs_get_u32(h, "accent", &u32) == ESP_OK) s_cfg.accent_rgb = u32 & 0xFFFFFF;
            if (nvs_get_u8(h, "chime", &u8) == ESP_OK) s_cfg.chime = u8;
            if (nvs_get_u8(h, "h24", &u8) == ESP_OK) s_cfg.clock_24h = u8;
            if (nvs_get_u8(h, "flip", &u8) == ESP_OK) s_cfg.flip_gesture = u8;
            if (nvs_get_u8(h, "rot", &u8) == ESP_OK) s_cfg.auto_rotate = u8;
            len = sizeof tz;
            if (nvs_get_str(h, "tz", tz, &len) != ESP_OK) strcpy(tz, "UTC0");
            len = sizeof ssid;
            if (nvs_get_str(h, "ssid", ssid, &len) != ESP_OK) ssid[0] = 0;
            len = sizeof pass;
            if (nvs_get_str(h, "pass", pass, &len) != ESP_OK) pass[0] = 0;
            nvs_close(h);
        } else {
            ESP_LOGW(TAG, "puck partition not provisioned: using puck 1 defaults");
        }
    }
    setenv("TZ", tz, 1);
    tzset();
    s_auto_rotate = s_cfg.auto_rotate;
    net_time_init(ssid, pass);
    fw_update_init(ssid, pass);
    if (!radio_prepare()) ESP_LOGW(TAG, "Wi-Fi stack not ready: no time sync or firmware update");
    memset(pass, 0, sizeof pass);
    ESP_LOGI(TAG, "puck %d, accent #%06lX, chime %d, TZ %s, auto-rotate %d, Wi-Fi %s", s_cfg.id,
             (unsigned long)s_cfg.accent_rgb, s_cfg.chime, tz, s_auto_rotate, ssid[0] ? "set" : "none");
}

static bool open_store(void)
{
    if (s_nvs) return true;
    esp_err_t err = nvs_flash_init();
    if (err == ESP_OK) err = nvs_open("kt", NVS_READWRITE, &s_nvs);
    if (err != ESP_OK) ESP_LOGE(TAG, "timer storage unavailable: %s", esp_err_to_name(err));
    return err == ESP_OK;
}

void hal_esp32_init(void)
{
    open_store();

    load_puck_config();

    // System time from the RTC (UTC). SNTP refines it while docked.
    int64_t utc = 0;
    s_time_valid = board_rtc_get(&utc);
    if (s_time_valid) {
        const struct timeval tv = {.tv_sec = (time_t)utc};
        settimeofday(&tv, NULL);
    }
    ESP_LOGI(TAG, "RTC time %s", s_time_valid ? "valid" : "NOT valid (ready-at hidden until synced)");

    reset_log_boot();
    blog_dump();
    pm_init();
    hal_power_t p;
    hal_power_get(&p);
    pm_update();
}

// ---- time -------------------------------------------------------------------------

int64_t hal_now_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

bool hal_clock_hold(int64_t delta_ms)
{
    // STOP survives a processor reset. Until both the new deadline and calendar
    // are durable, boot will restore the saved remaining time with the timer paused.
    int64_t target = hal_now_ms() + delta_ms;
    hal_power_t power;
    s_power_read_us = 0;
    hal_power_get(&power);
    return power.valid && power.vbus && target >= 1735689600000LL && target < 4102444800000LL && board_rtc_hold() == ESP_OK;
}

bool hal_clock_finish(int64_t delta_ms, bool snapshot_committed)
{
    if (!snapshot_committed) {
        ESP_LOGW(TAG, "clock correction deferred: RTC hold or timer save failed");
        net_time_complete(false);
        return false;
    }
    int64_t target = hal_now_ms() + delta_ms;
    const struct timeval tv = {.tv_sec = target / 1000, .tv_usec = (target % 1000) * 1000};
    if (settimeofday(&tv, NULL) != 0) {
        net_time_complete(false);
        return false;
    }
    s_time_valid = true;
    bool rtc_ok = board_rtc_set(tv.tv_sec) == ESP_OK;
    if (rtc_ok) ESP_LOGI(TAG, "synced; clock moved %+lld ms; RTC updated", (long long)delta_ms);
    else ESP_LOGE(TAG, "system clock synced; RTC update unconfirmed, retry scheduled");
    net_time_complete(rtc_ok);
    return true;
}

bool hal_time_valid(void)
{
    return s_time_valid;
}

void hal_local_hm(int64_t utc_ms, int *hour, int *minute)
{
    const time_t t = (time_t)(utc_ms / 1000);
    struct tm tm;
    localtime_r(&t, &tm);
    *hour = tm.tm_hour;
    *minute = tm.tm_min;
}

// ---- input ------------------------------------------------------------------------

static bool poll_imu(hal_input_t *out)
{
    const int64_t now = esp_timer_get_time();
    if (now - s_imu_read_us < IMU_PERIOD_US) return false;
    s_imu_read_us = now;
    float ax, ay, az;
    if (!board_imu_read(&ax, &ay, &az)) return false;
    if (!s_imu_primed) {
        s_gx = ax, s_gy = ay, s_gz = az;
        s_imu_primed = true;
        return false;
    }
    const float k = 0.2f;
    s_gx += k * (ax - s_gx);
    s_gy += k * (ay - s_gy);
    s_gz += k * (az - s_gz);

    // Face down / up with hysteresis, and a dwell so a quick tumble doesn't count.
    if (!s_face_down && s_gz < -0.85f) {
        if (s_face_down_since_us < 0) s_face_down_since_us = now;
        if (now - s_face_down_since_us >= FLIP_DWELL_US) {
            s_face_down = true;
            *out = (hal_input_t){.type = HAL_IN_FACE_DOWN};
            return true;
        }
    } else if (!s_face_down) {
        s_face_down_since_us = -1;
    }
    if (s_face_down && s_gz > -0.5f) {
        s_face_down = false;
        s_face_down_since_us = -1;
        *out = (hal_input_t){.type = HAL_IN_FACE_UP};
        return true;
    }

    // Upside down (opt-in). board_imu_read reports screen axes: upright reads y about
    // +1 g, upside down about -1 g (measured on the bring-up IMU page, 2026-11-28).
    if (s_auto_rotate) {
        const bool want = s_flipped ? s_gy < 0.6f : s_gy < -0.6f;
        if (want != s_flipped) {
            s_flipped = want;
            board_display_flip(s_flipped);
            lv_obj_invalidate(lv_screen_active());
            *out = (hal_input_t){.type = HAL_IN_ROTATION, .arg = s_flipped ? HAL_ROT_180 : HAL_ROT_0};
            return true;
        }
    }

    const float dx = ax - s_gx, dy = ay - s_gy, dz = az - s_gz;
    if (sqrtf(dx * dx + dy * dy + dz * dz) > MOTION_G && now - s_last_motion_us > MOTION_REPORT_US) {
        s_last_motion_us = now;
        *out = (hal_input_t){.type = HAL_IN_MOTION};
        return true;
    }
    return false;
}

static hal_input_t s_imu_event;
static bool s_have_imu, s_dump_requested;

void hal_service(void)
{
    hal_power_t p;
    hal_power_get(&p);  // refreshes the cache at most every 2 s
    net_time_poll(p.valid && p.vbus && !fw_update_active());  // never during an update
    fw_update_service();
    if (s_dump_requested) {
        blog_dump();
        TaskHandle_t input = xTaskGetHandle("input"), audio = xTaskGetHandle("audio");
        ESP_LOGI(TAG, "stack free minima (bytes): LVGL %u, input %u, audio %u; max key age %lld ms",
                 (unsigned)uxTaskGetStackHighWaterMark(NULL),
                 input ? (unsigned)uxTaskGetStackHighWaterMark(input) : 0,
                 audio ? (unsigned)uxTaskGetStackHighWaterMark(audio) : 0, (long long)(s_max_key_age_us / 1000));
        s_dump_requested = false;
    }
    blog_tick();
    radio_service();
    pm_update();
    s_have_imu = poll_imu(&s_imu_event);
}

bool hal_input_poll(hal_input_t *out)
{
    board_event_t ev;
    while (board_input_get(&ev, 0)) {
        switch (ev.type) {
        case BOARD_EV_PWR_SHORT: out->type = HAL_IN_PWR_SHORT; break;
        case BOARD_EV_PWR_LONG: out->type = HAL_IN_PWR_LONG; break;
        case BOARD_EV_BOOT_SHORT: out->type = HAL_IN_BOOT_SHORT; break;
        case BOARD_EV_BOOT_LONG: out->type = HAL_IN_BOOT_LONG; break;
        case BOARD_EV_VBUS_IN:
            s_power_read_us = 0;
            s_dump_requested = true;
            *out = (hal_input_t){.type = HAL_IN_DOCKED};
            return true;
        case BOARD_EV_VBUS_OUT:
            s_power_read_us = 0;
            *out = (hal_input_t){.type = HAL_IN_UNDOCKED};
            return true;
        case BOARD_EV_CHARGE_START:
        case BOARD_EV_CHARGE_DONE:
            s_power_read_us = 0;
            *out = (hal_input_t){.type = HAL_IN_BATTERY};
            return true;
        default: continue;  // PMIC key diagnostics
        }
        out->arg = 0;
        const int64_t age_us = esp_timer_get_time() - ev.at_us;
        if (age_us > s_max_key_age_us) s_max_key_age_us = age_us;
        out->at_ms = hal_now_ms() - age_us / 1000;
        return true;
    }
    int64_t delta;
    if (net_time_take_result(&delta)) {
        *out = (hal_input_t){.type = HAL_IN_TIME_JUMP, .arg = delta};
        return true;
    }
    if (s_have_imu) {
        s_have_imu = false;
        *out = s_imu_event;
        return true;
    }
    return false;
}

// ---- power ------------------------------------------------------------------------

void hal_power_get(hal_power_t *out)
{
    const int64_t now = esp_timer_get_time();
    if (s_power_read_us == 0 || now - s_power_read_us > POWER_PERIOD_US) {
        board_pmic_status_t st;
        board_pmic_status(&st, false);
        s_power = (hal_power_t){
            .valid = st.ok,
            .charger_fault = !st.charger_verified,
            .vbus = st.ok ? st.vbus : s_power.vbus,
            .charging = st.charging,
            .charge_done = st.charge_done,
            .battery_present = st.battery,
            .battery_pct = st.battery_pct,
            .battery_mv = st.battery_mv,
        };
        s_power_read_us = now;
        // One line when the charger or supply changes state, and every minute on USB (where
        // somebody may be watching): enough to check a battery and its charging from the log.
        static int64_t s_log_us;
        static int s_log_key = -1;
        const int key = st.vbus | st.battery << 1 | st.charger_state << 2;
        if (st.ok && (key != s_log_key || (st.vbus && now - s_log_us > 60000000))) {
            s_log_key = key;
            s_log_us = now;
            ESP_LOGI(TAG, "POWER usb %d (%d mV), sys %d mV, battery %s %d mV %d %%, charger state %d%s",
                     st.vbus, st.vbus_mv, st.sys_mv, st.battery ? "present" : "ABSENT", st.battery_mv,
                     st.battery_pct, st.charger_state,
                     st.charge_done ? " (done)" : st.charging ? " (charging)" : "");
        }
    }
    *out = s_power;
}

void hal_set_activity(hal_activity_t a)
{
    if (a == s_activity) return;
    s_activity = a;
    // Button polling: 20 Hz while anything is happening, 10 Hz when idle.
    board_input_set_poll_ms(a == HAL_ACT_IDLE ? 100 : 50);
    pm_update();
}

bool hal_power_off(void)
{
    hal_power_t power;
    s_power_read_us = 0;
    hal_power_get(&power);
    if (!power.valid || power.vbus) return false;
    ESP_LOGW(TAG, "powering off (idle off the dock, or battery critical)");
    return board_pmic_power_off();
}

// ---- display ----------------------------------------------------------------------

void hal_display_set_brightness(int pct)
{
    board_display_brightness(pct);
}

void hal_display_set_on(bool on)
{
    if (on == s_display_on) return;
    s_display_on = on;
    pm_update();
    board_display_sleep(!on);
}

// ---- audio ------------------------------------------------------------------------

void hal_audio_play(const hal_note_t *notes, size_t count, int volume)
{
#ifdef KT_TEST_MUTE
    (void)notes, (void)count, (void)volume;
    return;  // test build: silent (CMakeLists.txt KT_TEST_MUTE)
#endif
    board_note_t buf[32];
    if (count > 32) count = 32;
    for (size_t i = 0; i < count; i++) buf[i] = notes[i];  // same type (kt_note_t), flags included
    board_audio_play(buf, count, volume);
}

void hal_audio_stop(void)
{
    board_audio_stop();
}

// ---- persistence ------------------------------------------------------------------

bool hal_persist_load(const char *key, void *buf, size_t len)
{
    size_t got = len;
    return s_nvs && nvs_get_blob(s_nvs, key, buf, &got) == ESP_OK && got == len;
}

bool hal_persist_save(const char *key, const void *buf, size_t len)
{
    if (!open_store()) return false;
    if (nvs_set_blob(s_nvs, key, buf, len) != ESP_OK) return false;
    return nvs_commit(s_nvs) == ESP_OK;
}

// ---- rotation ---------------------------------------------------------------------

void hal_set_auto_rotate(bool on)
{
    s_auto_rotate = on;
    if (!on && s_flipped) {
        s_flipped = false;
        board_display_flip(false);
        lv_obj_invalidate(lv_screen_active());
    }
}

// ---- identity ---------------------------------------------------------------------

const hal_puck_config_t *hal_puck_config(void)
{
    return &s_cfg;
}
