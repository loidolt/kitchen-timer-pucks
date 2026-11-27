// hal.h on the real puck: board component + NVS + system time.
// Everything here runs on the LVGL task (the app controller's timer) unless noted.

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "board.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "hal.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "hal";

static bool s_time_valid;
static hal_puck_config_t s_cfg;
static hal_activity_t s_activity = HAL_ACT_ACTIVE;
static hal_power_t s_power;
static int64_t s_power_read_us;
static nvs_handle_t s_nvs;

// Motion detection from polled accelerometer samples (IMU INT1 can't wake us).
static float s_gx, s_gy, s_gz;
static int64_t s_imu_read_us, s_last_motion_us;
static bool s_face_down, s_imu_primed;

#define IMU_PERIOD_US (100 * 1000)
#define MOTION_G 0.12f
#define MOTION_REPORT_US (500 * 1000)
#define POWER_PERIOD_US (2 * 1000 * 1000)

static const uint32_t k_default_accents[4] = {0xFF9F1C, 0x2EC4B6, 0xE71D73, 0x7B61FF};

// ---- init (called from app_main before the UI starts) ------------------------------

static void load_puck_config(void)
{
    s_cfg = (hal_puck_config_t){.id = 1, .accent_rgb = k_default_accents[0], .chime = 0};
    char tz[64] = "UTC0";

    // Identity lives in its own NVS partition so re-provisioning never touches timer
    // state (firmware/partitions.csv). Missing values fall back to puck 1 defaults.
    if (nvs_flash_init_partition("puck") == ESP_OK) {
        nvs_handle_t h;
        if (nvs_open_from_partition("puck", "puck", NVS_READONLY, &h) == ESP_OK) {
            uint8_t u8;
            uint32_t u32;
            size_t len = sizeof tz;
            if (nvs_get_u8(h, "id", &u8) == ESP_OK && u8 >= 1 && u8 <= 4) {
                s_cfg.id = u8;
                s_cfg.accent_rgb = k_default_accents[u8 - 1];
                s_cfg.chime = (uint8_t)(u8 - 1);
            }
            if (nvs_get_u32(h, "accent", &u32) == ESP_OK) s_cfg.accent_rgb = u32 & 0xFFFFFF;
            if (nvs_get_u8(h, "chime", &u8) == ESP_OK) s_cfg.chime = u8;
            if (nvs_get_u8(h, "h24", &u8) == ESP_OK) s_cfg.clock_24h = u8;
            if (nvs_get_u8(h, "flip", &u8) == ESP_OK) s_cfg.flip_gesture = u8;
            if (nvs_get_str(h, "tz", tz, &len) != ESP_OK) strcpy(tz, "UTC0");
            nvs_close(h);
        } else {
            ESP_LOGW(TAG, "puck partition not provisioned: using puck 1 defaults");
        }
    }
    setenv("TZ", tz, 1);
    tzset();
    ESP_LOGI(TAG, "puck %d, accent #%06lX, chime %d, TZ %s", s_cfg.id, (unsigned long)s_cfg.accent_rgb, s_cfg.chime, tz);
}

void hal_esp32_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err == ESP_OK) nvs_open("kt", NVS_READWRITE, &s_nvs);
    else ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(err));

    load_puck_config();

    // System time from the RTC (UTC). SNTP refines it later (Phase 3).
    int64_t utc = 0;
    s_time_valid = board_rtc_get(&utc);
    if (s_time_valid) {
        const struct timeval tv = {.tv_sec = (time_t)utc};
        settimeofday(&tv, NULL);
    }
    ESP_LOGI(TAG, "RTC time %s", s_time_valid ? "valid" : "NOT valid (ready-at hidden until set)");
}

// ---- time -------------------------------------------------------------------------

int64_t hal_now_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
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

    // Face down / up with hysteresis.
    if (!s_face_down && s_gz < -0.85f) {
        s_face_down = true;
        *out = (hal_input_t){HAL_IN_FACE_DOWN, 0};
        return true;
    }
    if (s_face_down && s_gz > -0.5f) {
        s_face_down = false;
        *out = (hal_input_t){HAL_IN_FACE_UP, 0};
        return true;
    }

    const float dx = ax - s_gx, dy = ay - s_gy, dz = az - s_gz;
    if (sqrtf(dx * dx + dy * dy + dz * dz) > MOTION_G && now - s_last_motion_us > MOTION_REPORT_US) {
        s_last_motion_us = now;
        *out = (hal_input_t){HAL_IN_MOTION, 0};
        return true;
    }
    return false;
}

bool hal_input_poll(hal_input_t *out)
{
    board_event_t ev;
    while (board_input_get(&ev, 0)) {
        switch (ev.type) {
        case BOARD_EV_PWR_SHORT: *out = (hal_input_t){HAL_IN_PWR_SHORT, 0}; return true;
        case BOARD_EV_PWR_LONG: *out = (hal_input_t){HAL_IN_PWR_LONG, 0}; return true;
        case BOARD_EV_BOOT_SHORT: *out = (hal_input_t){HAL_IN_BOOT_SHORT, 0}; return true;
        case BOARD_EV_BOOT_LONG: *out = (hal_input_t){HAL_IN_BOOT_LONG, 0}; return true;
        case BOARD_EV_VBUS_IN:
            s_power_read_us = 0;
            *out = (hal_input_t){HAL_IN_DOCKED, 0};
            return true;
        case BOARD_EV_VBUS_OUT:
            s_power_read_us = 0;
            *out = (hal_input_t){HAL_IN_UNDOCKED, 0};
            return true;
        case BOARD_EV_CHARGE_START:
        case BOARD_EV_CHARGE_DONE:
            s_power_read_us = 0;
            *out = (hal_input_t){HAL_IN_BATTERY, 0};
            return true;
        default: break;  // PMIC key diagnostics: ignore
        }
    }
    return poll_imu(out);
}

// ---- power ------------------------------------------------------------------------

void hal_power_get(hal_power_t *out)
{
    const int64_t now = esp_timer_get_time();
    if (s_power_read_us == 0 || now - s_power_read_us > POWER_PERIOD_US) {
        board_pmic_status_t st;
        board_pmic_status(&st);
        s_power = (hal_power_t){
            .vbus = st.vbus,
            .charging = st.charging,
            .charge_done = st.charge_done,
            .battery_present = st.battery,
            .battery_pct = st.battery_pct,
            .battery_mv = st.battery_mv,
        };
        s_power_read_us = now;
    }
    *out = s_power;
}

void hal_set_activity(hal_activity_t a)
{
    if (a == s_activity) return;
    s_activity = a;
    // Phase 3: light sleep between frames and slower polling when RUNNING/IDLE.
    board_input_set_poll_ms(a == HAL_ACT_IDLE ? 100 : 50);
}

void hal_power_off(void)
{
    board_pmic_power_off();
}

// ---- display ----------------------------------------------------------------------

static bool s_display_on = true;

void hal_display_set_brightness(int pct)
{
    board_display_brightness(pct);
}

void hal_display_set_on(bool on)
{
    if (on == s_display_on) return;
    s_display_on = on;
    board_display_sleep(!on);
}

// ---- audio ------------------------------------------------------------------------

void hal_audio_play(const hal_note_t *notes, size_t count, int volume)
{
    board_note_t buf[32];
    if (count > 32) count = 32;
    for (size_t i = 0; i < count; i++) buf[i] = (board_note_t){notes[i].freq_hz, notes[i].dur_ms};
    board_audio_play(buf, count, volume);
}

void hal_audio_stop(void)
{
    board_audio_stop();
}

bool hal_audio_busy(void)
{
    return board_audio_busy();
}

// ---- persistence ------------------------------------------------------------------

bool hal_persist_load(const char *key, void *buf, size_t len)
{
    size_t got = len;
    return s_nvs && nvs_get_blob(s_nvs, key, buf, &got) == ESP_OK && got == len;
}

bool hal_persist_save(const char *key, const void *buf, size_t len)
{
    if (!s_nvs) return false;
    if (nvs_set_blob(s_nvs, key, buf, len) != ESP_OK) return false;
    return nvs_commit(s_nvs) == ESP_OK;
}

// ---- identity ---------------------------------------------------------------------

const hal_puck_config_t *hal_puck_config(void)
{
    return &s_cfg;
}
