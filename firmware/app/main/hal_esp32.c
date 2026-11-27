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
#include "esp_timer.h"
#include "hal.h"
#include "lvgl.h"
#include "net_time.h"
#include "peers.h"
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
static bool s_peer_listen_wanted, s_peer_listening;

#define FLIP_DWELL_US (700 * 1000)  // face down this long before it counts

#define IMU_PERIOD_US (100 * 1000)
#define MOTION_G 0.12f
#define MOTION_REPORT_US (500 * 1000)
#define POWER_PERIOD_US (2 * 1000 * 1000)

static const uint32_t k_default_accents[4] = {0xFF9F1C, 0x2EC4B6, 0xE71D73, 0x7B61FF};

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
    if (want) esp_pm_lock_acquire(lock);
    else esp_pm_lock_release(lock);
    *held = want;
}

static void pm_update(void)
{
    const bool active = s_activity == HAL_ACT_ACTIVE;
    hold(s_lock_awake, &s_awake_held, active || s_display_on || s_power.vbus || net_time_busy() || peers_busy());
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
static int64_t s_session_start_us = -1, s_next_blog_us;
static bool s_blog_docked_seen;  // on the dock at least once since boot

static void blog_save(void)
{
    if (!s_nvs) return;
    nvs_set_blob(s_nvs, "blog", s_blog, s_blog_n * sizeof(blog_entry_t));
    nvs_commit(s_nvs);
}

static void blog_dump(void)
{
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
    if (s_power.vbus) {
        s_blog_docked_seen = true;
        s_session_start_us = -1;
        return;
    }
    if (s_session_start_us < 0) {
        if (s_blog_docked_seen || s_blog_n == 0) {  // just left the dock: new session
            s_session_start_us = now;
            s_blog_n = 0;
        } else {  // booted off the dock: continue the stored session
            s_session_start_us = now - (int64_t)s_blog[s_blog_n - 1].minute * 60000000;
        }
        s_next_blog_us = now;
    }
    if (now < s_next_blog_us || s_blog_n >= BLOG_MAX) return;
    s_next_blog_us = now + BLOG_EVERY_US;
    s_blog[s_blog_n++] = (blog_entry_t){
        .minute = (uint16_t)((now - s_session_start_us) / 60000000),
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
    peers_init(s_cfg.id, s_cfg.accent_rgb, s_cfg.chime);
    if (!radio_prepare()) ESP_LOGW(TAG, "Wi-Fi stack not ready: no time sync or alarm sync");
    memset(pass, 0, sizeof pass);
    ESP_LOGI(TAG, "puck %d, accent #%06lX, chime %d, TZ %s, auto-rotate %d, Wi-Fi %s", s_cfg.id,
             (unsigned long)s_cfg.accent_rgb, s_cfg.chime, tz, s_auto_rotate, ssid[0] ? "set" : "none");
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

    // System time from the RTC (UTC). SNTP refines it while docked.
    int64_t utc = 0;
    s_time_valid = board_rtc_get(&utc);
    if (s_time_valid) {
        const struct timeval tv = {.tv_sec = (time_t)utc};
        settimeofday(&tv, NULL);
    }
    ESP_LOGI(TAG, "RTC time %s", s_time_valid ? "valid" : "NOT valid (ready-at hidden until synced)");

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
            *out = (hal_input_t){HAL_IN_FACE_DOWN, 0};
            return true;
        }
    } else if (!s_face_down) {
        s_face_down_since_us = -1;
    }
    if (s_face_down && s_gz > -0.5f) {
        s_face_down = false;
        s_face_down_since_us = -1;
        *out = (hal_input_t){HAL_IN_FACE_UP, 0};
        return true;
    }

    // Upside down (opt-in until the axis is confirmed on hardware). ASSUMPTION from the
    // bring-up IMU page: upright reads y about -1 g, upside down y about +1 g.
    if (s_auto_rotate) {
        const bool want = s_flipped ? s_gy > -0.6f : s_gy > 0.6f;
        if (want != s_flipped) {
            s_flipped = want;
            board_display_flip(s_flipped);
            lv_obj_invalidate(lv_screen_active());
            *out = (hal_input_t){HAL_IN_ROTATION, s_flipped ? HAL_ROT_180 : HAL_ROT_0};
            return true;
        }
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
    hal_power_t p;
    hal_power_get(&p);  // refreshes the cache at most every 2 s
    net_time_poll(p.vbus);
    blog_tick();
    peers_poll();
    // Listen for other pucks only on the dock: the radio costs ~100 mA.
    const bool listen = s_peer_listen_wanted && p.vbus;
    if (listen != s_peer_listening) {
        peers_set_listen(listen);
        s_peer_listening = listen;
    }
    pm_update();

    int peer;
    if (peers_take(&peer)) {
        *out = (hal_input_t){HAL_IN_PEER, peer};
        return true;
    }

    int64_t delta_ms;
    if (net_time_take_result(&delta_ms)) {
        const bool was_valid = s_time_valid;
        s_time_valid = true;
        // Seconds are plenty: timers are shown to the second.
        *out = (hal_input_t){HAL_IN_TIME_JUMP, (int32_t)(delta_ms / 1000)};
        if (was_valid && delta_ms > -1000 && delta_ms < 1000) out->type = HAL_IN_NONE;
        if (out->type != HAL_IN_NONE) return true;
    }

    board_event_t ev;
    while (board_input_get(&ev, 0)) {
        switch (ev.type) {
        case BOARD_EV_PWR_SHORT: *out = (hal_input_t){HAL_IN_PWR_SHORT, 0}; return true;
        case BOARD_EV_PWR_LONG: *out = (hal_input_t){HAL_IN_PWR_LONG, 0}; return true;
        case BOARD_EV_BOOT_SHORT: *out = (hal_input_t){HAL_IN_BOOT_SHORT, 0}; return true;
        case BOARD_EV_BOOT_LONG: *out = (hal_input_t){HAL_IN_BOOT_LONG, 0}; return true;
        case BOARD_EV_VBUS_IN:
            s_power_read_us = 0;
            blog_dump();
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
    // Button polling: 20 Hz while anything is happening, 10 Hz when idle.
    board_input_set_poll_ms(a == HAL_ACT_IDLE ? 100 : 50);
    pm_update();
}

void hal_power_off(void)
{
    ESP_LOGW(TAG, "powering off (idle off the dock, or battery critical)");
    board_pmic_power_off();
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

// ---- other pucks / rotation -------------------------------------------------------

void hal_peer_announce(bool alarming)
{
    peers_announce(alarming);
}

void hal_peer_listen(bool on)
{
    s_peer_listen_wanted = on;
}

bool hal_peer_get(int id, hal_peer_t *out)
{
    return peers_get(id, out);
}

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
