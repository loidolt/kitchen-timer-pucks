// Shared Wi-Fi radio: started while anyone needs it, stopped when nobody does.
// Users: SNTP time sync and firmware update. Both connect to the access point, and both
// run only on the dock: the radio never starts on battery.
#pragma once

#include <stdbool.h>

typedef enum {
    RADIO_NTP = 1 << 0,
    RADIO_OTA = 1 << 3,
} radio_user_t;

// Bring the Wi-Fi stack up without starting the radio (no current drawn). Call once at
// boot so the first radio_acquire() does not stall the UI thread with the one-time driver
// set-up.
bool radio_prepare(void);
bool radio_acquire(radio_user_t user);  // false if the Wi-Fi stack failed to start
void radio_release(radio_user_t user);
// Retry a pending stop after an asynchronous disconnect.
void radio_service(void);
