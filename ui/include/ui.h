// Screen interface. The app controller calls these; a screen implementation draws.
// Today: ui_debug.c (a functional placeholder). Phase 2 replaces it with the chosen
// visual direction behind the same three functions.

#pragma once

#include "app.h"

#ifdef __cplusplus
extern "C" {
#endif

void ui_create(const app_view_t *v);
void ui_update(const app_view_t *v);  // called when anything visible changed
void ui_destroy(void);

#ifdef __cplusplus
}
#endif
