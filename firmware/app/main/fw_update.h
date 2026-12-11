// Firmware update over Wi-Fi: implements the hal_update_*() part of hal.h.
#pragma once

#include <stdbool.h>

// Wi-Fi credentials from the puck partition (copied).
void fw_update_init(const char *ssid, const char *pass);
// From hal_service(): joins, restarts after an upload, confirms a trial image.
void fw_update_service(void);
// Settings > FIRMWARE UPDATE is open: time sync must not touch the Wi-Fi connection.
bool fw_update_active(void);
