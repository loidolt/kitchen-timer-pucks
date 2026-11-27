// ESP-NOW alarm sync between pucks (brief: "phase 2, never required for core function").
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"

void peers_init(uint8_t my_id, uint32_t accent_rgb, uint8_t chime);
void peers_set_listen(bool on);      // the HAL turns this on only while docked
void peers_announce(bool alarming);  // short broadcast burst
void peers_poll(void);               // call often: ends send bursts
bool peers_busy(void);               // a send burst is in progress (keep awake)
bool peers_take(int *signed_id);     // next received event: +id going, -id stopped
bool peers_get(int id, hal_peer_t *out);
