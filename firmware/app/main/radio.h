// Shared Wi-Fi radio: started while anyone needs it, stopped when nobody does.
// Users: SNTP time sync, firmware update, ESP-NOW listening (docked), ESP-NOW sending (alarm
// bursts). Time sync and firmware update connect to the access point (station users).
#pragma once

#include <stdbool.h>

typedef enum {
    RADIO_NTP = 1 << 0,
    RADIO_PEERS_RX = 1 << 1,
    RADIO_PEERS_TX = 1 << 2,
    RADIO_OTA = 1 << 3,
} radio_user_t;

// ESP-NOW channel while not connected to an access point. All pucks use the same one.
#define RADIO_PEER_CHANNEL 1

// Bring the Wi-Fi stack up without starting the radio (no current drawn). Call once at
// boot so the first radio_acquire(), which may be the moment an alarm starts, does not
// stall the UI thread with the one-time driver set-up.
bool radio_prepare(void);
bool radio_acquire(radio_user_t user);  // false if the Wi-Fi stack failed to start
void radio_release(radio_user_t user);
// A station user (time sync or firmware update) holds the radio on the access point's channel.
bool radio_sync_in_use(void);
// Retry a pending stop or channel change after asynchronous disconnect.
void radio_service(void);
// Back to the ESP-NOW channel after a station connection ended.
void radio_park_channel(void);
