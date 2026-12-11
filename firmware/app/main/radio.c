#include "radio.h"

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_timer.h"

static const char *TAG = "radio";

static bool s_netif_ready, s_wifi_ready, s_stack_up, s_started;
static unsigned s_users;
static bool s_needs_park;
static int64_t s_retry_us;

#define STATION_USERS (RADIO_NTP | RADIO_OTA)

static bool stack_up(void)
{
    if (s_stack_up) return true;
    if (esp_netif_init() != ESP_OK) return false;
    const esp_err_t e = esp_event_loop_create_default();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) return false;
    if (!s_netif_ready) {
        esp_netif_config_t config = ESP_NETIF_DEFAULT_WIFI_STA();
        esp_netif_t *sta = esp_netif_new(&config);
        if (!sta) return false;
        if (esp_netif_attach_wifi_station(sta) != ESP_OK || esp_wifi_set_default_wifi_sta_handlers() != ESP_OK) {
            esp_netif_destroy_default_wifi(sta);
            return false;
        }
        s_netif_ready = true;
    }
    if (!s_wifi_ready) {
        wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
        if (esp_wifi_init(&init) != ESP_OK) return false;
        s_wifi_ready = true;
    }
    if (esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK || esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK) return false;
    s_stack_up = true;
    return true;
}

bool radio_prepare(void)
{
    return stack_up();
}

bool radio_acquire(radio_user_t user)
{
    if (!stack_up()) {
        ESP_LOGE(TAG, "Wi-Fi stack init failed");
        return false;
    }
    s_users |= user;
    if (user & STATION_USERS) s_needs_park = true;
    if (!s_started) {
        if (esp_wifi_start() != ESP_OK) {
            s_users &= ~user;
            return false;
        }
        s_started = true;
        s_needs_park = true;
        esp_wifi_set_ps(WIFI_PS_NONE);  // reliable ESP-NOW reception; only used while docked or briefly
        radio_park_channel();
        ESP_LOGI(TAG, "on");
    }
    return true;
}

void radio_release(radio_user_t user)
{
    s_users &= ~user;
    s_retry_us = 0;
    radio_service();
}

bool radio_sync_in_use(void)
{
    return (s_users & STATION_USERS) != 0;
}

void radio_service(void)
{
    if (!s_started || esp_timer_get_time() < s_retry_us) return;
    if (s_users == 0) {
        if (esp_wifi_stop() == ESP_OK) {
            s_started = false;
            ESP_LOGI(TAG, "off");
        } else {
            s_retry_us = esp_timer_get_time() + 1000000;
        }
    } else if (s_needs_park && !radio_sync_in_use()) {
        radio_park_channel();
    }
}

void radio_park_channel(void)
{
    if (!s_started || radio_sync_in_use()) return;
    s_needs_park = esp_wifi_set_channel(RADIO_PEER_CHANNEL, WIFI_SECOND_CHAN_NONE) != ESP_OK;
    if (s_needs_park) s_retry_us = esp_timer_get_time() + 1000000;
}
