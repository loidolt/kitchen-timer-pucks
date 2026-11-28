#pragma once

#include <stdbool.h>
#include <stdint.h>

// Call once with the provisioned Wi-Fi (empty SSID disables time sync).
void net_time_init(const char *ssid, const char *pass);
// Call often (UI thread). Starts, supervises and ends syncs; only syncs while docked.
void net_time_poll(bool docked);
bool net_time_busy(void);
// Complete this attempt after the controller commits the timer and RTC.
void net_time_complete(bool ok);
// Proposed correction. Wall time has not changed yet.
bool net_time_take_result(int64_t *delta_ms);
