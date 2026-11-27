#pragma once

#include "lvgl.h"

lv_display_t *headless_display_create(void);
int headless_run(const char *script);  // returns process exit code
