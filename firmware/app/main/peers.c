#include "peers.h"

#include <string.h>

#include "esp_log.h"
#include "esp_now.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "radio.h"

static const char *TAG = "peers";

#define MAGIC 0x4B50544Bu  // "KTPK"
#define VERSION 1
#define BURST_MS 300

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t version;
    uint8_t id;
    uint8_t alarming;
    uint8_t chime;
    uint32_t accent_rgb;
    uint16_t seq;
    uint16_t reserved;
} peer_msg_t;

static const uint8_t k_broadcast[ESP_NOW_ETH_ALEN] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static uint8_t s_id, s_chime;
static uint32_t s_accent;
static uint16_t s_seq;
static bool s_listen, s_now_up, s_tx;
static int64_t s_tx_until_us;
static QueueHandle_t s_rx;
static hal_peer_t s_info[5];
static bool s_heard[5];
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

// Runs in the Wi-Fi task. Anyone nearby could send this; the worst a spoof can do is a
// soft chime, so a magic number and version check are enough.
static void on_recv(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    (void)info;
    if (len != sizeof(peer_msg_t)) return;
    peer_msg_t m;
    memcpy(&m, data, sizeof m);
    if (m.magic != MAGIC || m.version != VERSION || m.id < 1 || m.id > 4 || m.id == s_id) return;
    portENTER_CRITICAL(&s_mux);
    s_info[m.id] = (hal_peer_t){.accent_rgb = m.accent_rgb & 0xFFFFFF, .chime = m.chime};
    s_heard[m.id] = true;
    portEXIT_CRITICAL(&s_mux);
    const int ev = m.alarming ? m.id : -(int)m.id;
    xQueueSend(s_rx, &ev, 0);
}

static bool now_up(void)
{
    if (s_now_up) return true;
    if (esp_now_init() != ESP_OK) return false;
    esp_now_register_recv_cb(on_recv);
    esp_now_peer_info_t peer = {.channel = 0, .ifidx = WIFI_IF_STA, .encrypt = false};
    memcpy(peer.peer_addr, k_broadcast, sizeof k_broadcast);
    esp_now_add_peer(&peer);
    s_now_up = true;
    return true;
}

static void now_down_if_unused(void)
{
    if (s_now_up && !s_listen && !s_tx) {
        esp_now_deinit();
        s_now_up = false;
    }
}

void peers_init(uint8_t my_id, uint32_t accent_rgb, uint8_t chime)
{
    s_id = my_id;
    s_accent = accent_rgb;
    s_chime = chime;
    s_rx = xQueueCreate(8, sizeof(int));
}

void peers_set_listen(bool on)
{
    if (on == s_listen) return;
    if (on) {
        if (!radio_acquire(RADIO_PEERS_RX) || !now_up()) {
            ESP_LOGW(TAG, "cannot listen");
            radio_release(RADIO_PEERS_RX);
            return;
        }
        s_listen = true;
        ESP_LOGI(TAG, "listening for other pucks");
    } else {
        s_listen = false;
        now_down_if_unused();
        radio_release(RADIO_PEERS_RX);
    }
}

void peers_announce(bool alarming)
{
    if (!radio_acquire(RADIO_PEERS_TX)) return;
    s_tx = true;
    s_tx_until_us = esp_timer_get_time() + BURST_MS * 1000;
    if (!now_up()) return;
    const peer_msg_t m = {
        .magic = MAGIC,
        .version = VERSION,
        .id = s_id,
        .alarming = alarming,
        .chime = s_chime,
        .accent_rgb = s_accent,
        .seq = ++s_seq,
    };
    // Broadcasts are not acknowledged: send twice. The app repeats every 5 s anyway.
    esp_now_send(k_broadcast, (const uint8_t *)&m, sizeof m);
    esp_now_send(k_broadcast, (const uint8_t *)&m, sizeof m);
}

void peers_poll(void)
{
    if (s_tx && esp_timer_get_time() > s_tx_until_us) {
        s_tx = false;
        now_down_if_unused();
        radio_release(RADIO_PEERS_TX);
    }
}

bool peers_busy(void)
{
    return s_tx;
}

bool peers_take(int *signed_id)
{
    return s_rx && xQueueReceive(s_rx, signed_id, 0) == pdTRUE;
}

bool peers_get(int id, hal_peer_t *out)
{
    if (id < 1 || id > 4) return false;
    portENTER_CRITICAL(&s_mux);
    const bool heard = s_heard[id];
    if (heard) *out = s_info[id];
    portEXIT_CRITICAL(&s_mux);
    return heard;
}
