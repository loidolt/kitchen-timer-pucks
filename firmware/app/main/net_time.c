// Wi-Fi + SNTP time sync, only while docked (the dock pays for the radio).
//
// A sync joins Wi-Fi, waits for SNTP, writes the result to the RTC, reports how far the
// wall clock moved (so running timers keep their remaining time) and switches Wi-Fi off.
// Runs again every 6 h while docked; after a failure, retries in 10 min.

#include "net_time.h"

#include <string.h>
#include <sys/time.h>

#include "board.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"

static const char *TAG = "net_time";

#define SYNC_EVERY_US (6LL * 3600 * 1000000)
#define RETRY_AFTER_US (10LL * 60 * 1000000)
#define SYNC_TIMEOUT_US (45LL * 1000000)

typedef enum { NT_IDLE, NT_RUNNING } nt_state_t;

static char s_ssid[33], s_pass[64];
static bool s_configured, s_stack_up;
static nt_state_t s_state = NT_IDLE;
static int64_t s_started_us, s_next_us;
static volatile bool s_synced;      // set by the SNTP callback
static volatile bool s_sntp_on;     // SNTP client started (event task)
static bool s_have_result;
static int64_t s_delta_ms;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

static int64_t wall_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

static int64_t mono_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static struct timeval s_ntp_tv;  // time from the server, not applied yet
static int64_t s_ntp_mono_ms;     // monotonic time when it arrived

// Overrides lwIP's weak default, which would step the system clock from the SNTP task.
// We only record the result; net_time_poll() applies it on the UI thread, in the same
// step that shifts the timers' stored end times, so no tick ever sees a half-applied jump.
void sntp_sync_time(struct timeval *tv)
{
    portENTER_CRITICAL(&s_mux);
    s_ntp_tv = *tv;
    s_ntp_mono_ms = mono_ms();
    portEXIT_CRITICAL(&s_mux);
    sntp_set_sync_status(SNTP_SYNC_STATUS_COMPLETED);
    s_synced = true;
}

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) esp_wifi_connect();
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED && s_state == NT_RUNNING) esp_wifi_connect();
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ESP_LOGI(TAG, "Wi-Fi up, asking NTP");
        esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
        if (!s_sntp_on && esp_netif_sntp_init(&cfg) == ESP_OK) s_sntp_on = true;
    }
}

static bool stack_up(void)
{
    if (s_stack_up) return true;
    if (esp_netif_init() != ESP_OK) return false;
    esp_err_t e = esp_event_loop_create_default();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) return false;
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&init) != ESP_OK) return false;
    esp_wifi_set_storage(WIFI_STORAGE_RAM);  // credentials come from the puck partition
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL);
    s_stack_up = true;
    return true;
}

static void start_sync(void)
{
    if (!stack_up()) {
        ESP_LOGE(TAG, "network stack init failed");
        s_next_us = esp_timer_get_time() + RETRY_AFTER_US;
        return;
    }
    wifi_config_t wc = {0};
    memcpy(wc.sta.ssid, s_ssid, strlen(s_ssid));
    memcpy(wc.sta.password, s_pass, strlen(s_pass));
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wc);
    s_synced = false;
    s_state = NT_RUNNING;
    s_started_us = esp_timer_get_time();
    ESP_LOGI(TAG, "sync: joining \"%s\"", s_ssid);
    esp_wifi_start();
}

static void stop_sync(bool ok)
{
    s_state = NT_IDLE;  // first: the disconnect event must not reconnect
    if (s_sntp_on) {
        esp_netif_sntp_deinit();
        s_sntp_on = false;
    }
    esp_wifi_stop();
    s_next_us = esp_timer_get_time() + (ok ? SYNC_EVERY_US : RETRY_AFTER_US);
}

void net_time_init(const char *ssid, const char *pass)
{
    snprintf(s_ssid, sizeof s_ssid, "%s", ssid ? ssid : "");
    snprintf(s_pass, sizeof s_pass, "%s", pass ? pass : "");
    s_configured = s_ssid[0] != 0;
    s_next_us = 5LL * 1000000;  // first chance a few seconds after boot
    if (!s_configured) ESP_LOGW(TAG, "no Wi-Fi provisioned: clock comes from the RTC only");
}

void net_time_poll(bool docked)
{
    if (!s_configured) return;
    const int64_t now = esp_timer_get_time();

    if (s_state == NT_RUNNING) {
        if (!docked) {
            ESP_LOGI(TAG, "undocked: sync abandoned");
            stop_sync(false);
        } else if (s_synced) {
            portENTER_CRITICAL(&s_mux);
            const struct timeval got = s_ntp_tv;
            const int64_t got_mono = s_ntp_mono_ms;
            portEXIT_CRITICAL(&s_mux);
            const int64_t new_wall = (int64_t)got.tv_sec * 1000 + got.tv_usec / 1000 + (mono_ms() - got_mono);
            const int64_t delta = new_wall - wall_ms();
            const struct timeval tv = {.tv_sec = (time_t)(new_wall / 1000), .tv_usec = (suseconds_t)((new_wall % 1000) * 1000)};
            settimeofday(&tv, NULL);
            board_rtc_set(tv.tv_sec);
            portENTER_CRITICAL(&s_mux);
            s_delta_ms = delta;
            s_have_result = true;
            portEXIT_CRITICAL(&s_mux);
            ESP_LOGI(TAG, "synced; clock moved %+lld ms; RTC updated", (long long)delta);
            stop_sync(true);
        } else if (now - s_started_us > SYNC_TIMEOUT_US) {
            ESP_LOGW(TAG, "sync timed out");
            stop_sync(false);
        }
        return;
    }
    if (docked && now >= s_next_us) start_sync();
}

bool net_time_busy(void)
{
    return s_state == NT_RUNNING;
}

bool net_time_take_result(int64_t *delta_ms)
{
    bool r;
    portENTER_CRITICAL(&s_mux);
    r = s_have_result;
    if (r) *delta_ms = s_delta_ms;
    s_have_result = false;
    portEXIT_CRITICAL(&s_mux);
    return r;
}
