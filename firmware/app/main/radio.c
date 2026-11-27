#include "radio.h"

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"

static const char *TAG = "radio";

static bool s_stack_up, s_started;
static unsigned s_users;

static bool stack_up(void)
{
    if (s_stack_up) return true;
    if (esp_netif_init() != ESP_OK) return false;
    const esp_err_t e = esp_event_loop_create_default();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) return false;
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&init) != ESP_OK) return false;
    esp_wifi_set_storage(WIFI_STORAGE_RAM);  // credentials come from the puck partition
    esp_wifi_set_mode(WIFI_MODE_STA);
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
    if (!s_started) {
        if (esp_wifi_start() != ESP_OK) {
            s_users &= ~user;
            return false;
        }
        s_started = true;
        esp_wifi_set_ps(WIFI_PS_NONE);  // reliable ESP-NOW reception; only used while docked or briefly
        radio_park_channel();
        ESP_LOGI(TAG, "on");
    }
    return true;
}

void radio_release(radio_user_t user)
{
    s_users &= ~user;
    if (s_started && s_users == 0) {
        esp_wifi_stop();
        s_started = false;
        ESP_LOGI(TAG, "off");
    }
}

bool radio_in_use(void)
{
    return s_started;
}

void radio_park_channel(void)
{
    if (s_started) esp_wifi_set_channel(RADIO_PEER_CHANNEL, WIFI_SECOND_CHAN_NONE);
}
