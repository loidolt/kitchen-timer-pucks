// The UI task owns the Wi-Fi lease and SNTP lifecycle. lwIP only publishes a sample.
#include "net_time.h"

#include <stdio.h>
#include <string.h>
#include <sys/time.h>

#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "radio.h"

static const char *TAG = "net_time";
#define SYNC_EVERY_US (6LL * 3600 * 1000000)
#define RETRY_AFTER_US (10LL * 60 * 1000000)
#define SYNC_TIMEOUT_US (45LL * 1000000)

static char s_ssid[33], s_pass[64];
static int64_t s_started_us, s_next_us;
static bool s_running, s_client;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_accept, s_received;
static int64_t s_wall_minus_uptime_ms;

// Override lwIP's weak hook. Only the controller may move wall time and timer deadlines.
void sntp_sync_time(struct timeval *tv)
{
    int64_t offset = (int64_t)tv->tv_sec * 1000 + tv->tv_usec / 1000 - esp_timer_get_time() / 1000;
    portENTER_CRITICAL(&s_mux);
    if (s_accept) {
        s_wall_minus_uptime_ms = offset;
        s_received = true;
    }
    portEXIT_CRITICAL(&s_mux);
    sntp_set_sync_status(SNTP_SYNC_STATUS_COMPLETED);
}

void net_time_complete(bool ok)
{
    portENTER_CRITICAL(&s_mux);
    s_accept = false;
    s_received = false;
    portEXIT_CRITICAL(&s_mux);
    // Synchronous deinit on the TCP/IP thread retires callbacks before another attempt.
    if (s_client) esp_netif_sntp_deinit();
    s_client = false;
    if (s_running) {
        esp_wifi_disconnect();
        radio_release(RADIO_NTP);
    }
    s_running = false;
    s_next_us = esp_timer_get_time() + (ok ? SYNC_EVERY_US : RETRY_AFTER_US);
}

void net_time_init(const char *ssid, const char *pass)
{
    snprintf(s_ssid, sizeof s_ssid, "%s", ssid);
    snprintf(s_pass, sizeof s_pass, "%s", pass);
    s_next_us = 5LL * 1000000;
}

void net_time_poll(bool docked)
{
    int64_t now = esp_timer_get_time();
    if (!s_ssid[0]) return;
    if (!s_running) {
        if (!docked || now < s_next_us) return;
        if (!radio_acquire(RADIO_NTP)) {
            net_time_complete(false);
            return;
        }
        wifi_config_t wc = {0};
        memcpy(wc.sta.ssid, s_ssid, strlen(s_ssid));
        memcpy(wc.sta.password, s_pass, strlen(s_pass));
        wc.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
        wc.sta.failure_retry_cnt = 2;
        s_running = true;
        s_started_us = now;
        if (esp_wifi_set_config(WIFI_IF_STA, &wc) != ESP_OK || esp_wifi_connect() != ESP_OK) net_time_complete(false);
        return;
    }
    if (!docked || now - s_started_us >= SYNC_TIMEOUT_US) {
        ESP_LOGW(TAG, "sync abandoned or timed out");
        net_time_complete(false);
        return;
    }
    if (!s_client) {
        esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        esp_netif_ip_info_t ip;
        wifi_ap_record_t ap;
        if (!sta || esp_wifi_sta_get_ap_info(&ap) != ESP_OK ||
            esp_netif_get_ip_info(sta, &ip) != ESP_OK || !ip.ip.addr) return;
        esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
        portENTER_CRITICAL(&s_mux);
        s_accept = true;
        portEXIT_CRITICAL(&s_mux);
        s_client = esp_netif_sntp_init(&cfg) == ESP_OK;
        if (!s_client) net_time_complete(false);
    }
}

bool net_time_busy(void)
{
    return s_running;
}

bool net_time_take_result(int64_t *delta_ms)
{
    portENTER_CRITICAL(&s_mux);
    bool ready = s_received;
    int64_t offset = s_wall_minus_uptime_ms;
    s_received = false;
    portEXIT_CRITICAL(&s_mux);
    if (ready) {
        struct timeval tv;
        gettimeofday(&tv, NULL);
        *delta_ms = offset + esp_timer_get_time() / 1000 - ((int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000);
    }
    return ready;
}
