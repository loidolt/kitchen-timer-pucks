// Kitchen puck firmware entry point.

#include "app.h"
#include "board.h"
#include "bsp/esp-bsp.h"
#include "esp_log.h"

void hal_esp32_init(void);

static const char *TAG = "puck";

void app_main(void)
{
    ESP_LOGI(TAG, "kitchen puck starting");
    board_init();
    hal_esp32_init();

    lv_display_t *disp = board_display_start();
    if (!disp) {
        ESP_LOGE(TAG, "display start failed");
        return;
    }
    board_input_start(50);

    bsp_display_lock(0);
    app_init();  // restores a running timer or alarm from NVS
    bsp_display_unlock();
    ESP_LOGI(TAG, "running");
}
