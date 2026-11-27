// Shared Wi-Fi radio: started while anyone needs it, stopped when nobody does.
// Users: SNTP time sync, ESP-NOW listening (docked), ESP-NOW sending (alarm bursts).
#pragma once

#include <stdbool.h>

typedef enum {
    RADIO_NTP = 1 << 0,
    RADIO_PEERS_RX = 1 << 1,
    RADIO_PEERS_TX = 1 << 2,
} radio_user_t;

// ESP-NOW channel while not connected to an access point. All pucks use the same one.
#define RADIO_PEER_CHANNEL 1

bool radio_acquire(radio_user_t user);  // false if the Wi-Fi stack failed to start
void radio_release(radio_user_t user);
bool radio_in_use(void);
// Back to the ESP-NOW channel after a station connection ended.
void radio_park_channel(void);
