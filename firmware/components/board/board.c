#include "board.h"

#include "bsp/esp-bsp.h"
#include "esp_check.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/task.h"

static const char *TAG = "board";

static esp_io_expander_handle_t s_exp;
static board_init_report_t s_report = {
    .expander = ESP_ERR_INVALID_STATE,
    .pmic = ESP_ERR_INVALID_STATE,
    .rtc = ESP_ERR_INVALID_STATE,
    .imu = ESP_ERR_INVALID_STATE,
    .audio = ESP_ERR_INVALID_STATE,
};
static int s_brightness = 100;

#define BIT_EXIO(n) (1U << (n))
#define EXIO_OUTPUTS                                                                    \
    (BIT_EXIO(BOARD_EXIO_LCD_RESET) | BIT_EXIO(BOARD_EXIO_DSI_PWR_EN) |                 \
     BIT_EXIO(BOARD_EXIO_TP_RESET) | BIT_EXIO(BOARD_EXIO_SD_CS))
#define EXIO_INPUTS                                                                     \
    (BIT_EXIO(BOARD_EXIO_RTC_INT) | BIT_EXIO(BOARD_EXIO_PWR_KEY) |                      \
     BIT_EXIO(BOARD_EXIO_AXP_IRQ) | BIT_EXIO(BOARD_EXIO_IMU_INT1))

static esp_err_t expander_init(void)
{
    s_exp = bsp_io_expander_init();
    ESP_RETURN_ON_FALSE(s_exp, ESP_FAIL, TAG, "TCA9554 not found");

    // TCA9554 output latches reset high. The expander API requires output direction first.
    ESP_RETURN_ON_ERROR(esp_io_expander_set_dir(s_exp, EXIO_OUTPUTS, IO_EXPANDER_OUTPUT), TAG, "dir out");
    ESP_RETURN_ON_ERROR(esp_io_expander_set_level(s_exp, EXIO_OUTPUTS, 1), TAG, "level");
    ESP_RETURN_ON_ERROR(esp_io_expander_set_dir(s_exp, EXIO_INPUTS, IO_EXPANDER_INPUT), TAG, "dir in");

    // Hardware reset of panel and touch, as Waveshare's demos do: low, then high.
    const uint32_t resets = BIT_EXIO(BOARD_EXIO_LCD_RESET) | BIT_EXIO(BOARD_EXIO_TP_RESET);
    ESP_RETURN_ON_ERROR(esp_io_expander_set_level(s_exp, resets, 0), TAG, "reset low");
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_ERROR(esp_io_expander_set_level(s_exp, resets, 1), TAG, "reset high");
    vTaskDelay(pdMS_TO_TICKS(120));
    return ESP_OK;
}

esp_err_t board_init(void)
{
    ESP_RETURN_ON_ERROR(bsp_i2c_init(), TAG, "I2C init");

    s_report.expander = expander_init();
    s_report.pmic = board_pmic_init();
    s_report.rtc = board_rtc_init();
    s_report.imu = board_imu_init();

    ESP_LOGI(TAG, "init: expander=%s pmic=%s rtc=%s imu=%s", esp_err_to_name(s_report.expander),
             esp_err_to_name(s_report.pmic), esp_err_to_name(s_report.rtc),
             esp_err_to_name(s_report.imu));
    return s_report.expander;
}

const board_init_report_t *board_init_report(void)
{
    return &s_report;
}

static uint32_t lv_tick_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

lv_display_t *board_display_start(void)
{
    // Same settings as bsp_display_start(), except for the LVGL tick. The port drives it
    // from a 5 ms periodic esp_timer, and every esp_timer alarm wakes the chip from light
    // sleep: 200 wake-ups a second with nothing to do. LVGL reads the time from esp_timer
    // directly instead (it keeps counting through light sleep) and the port's timer is
    // slowed to once a second, where it is harmless.
    bsp_display_cfg_t cfg = {
        .lvgl_port_cfg = ESP_LVGL_PORT_INIT_CONFIG(),
        .buffer_size = BSP_LCD_DRAW_BUFF_SIZE,
        .double_buffer = BSP_LCD_DRAW_BUFF_DOUBLE,
        .flags = {
            .buff_dma = false,
            .buff_spiram = true,
        },
    };
    cfg.lvgl_port_cfg.timer_period_ms = 1000;
    lv_display_t *disp = bsp_display_start_with_config(&cfg);
    if (disp) {
        bsp_display_lock(0);
        lv_tick_set_cb(lv_tick_ms);
        bsp_display_unlock();
        s_report.audio = board_audio_init();
    }
    return disp;
}

i2c_master_bus_handle_t board_i2c(void)
{
    return bsp_i2c_get_handle();
}

int board_i2c_scan(uint8_t *found, int max)
{
    int n = 0;
    for (uint8_t addr = 0x08; addr < 0x78 && n < max; addr++) {
        if (i2c_master_probe(board_i2c(), addr, 20) == ESP_OK) found[n++] = addr;
    }
    return n;
}

esp_err_t board_exio_read(uint8_t *levels)
{
    if (!s_exp) return ESP_ERR_INVALID_STATE;
    uint32_t v = 0;
    esp_err_t err = esp_io_expander_get_level(s_exp, 0xFF, &v);
    *levels = (uint8_t)v;
    return err;
}

esp_err_t board_exio_write(uint8_t pin, bool level)
{
    if (!s_exp) return ESP_ERR_INVALID_STATE;
    return esp_io_expander_set_level(s_exp, BIT_EXIO(pin), level ? 1 : 0);
}

// ---- Display ----------------------------------------------------------------------

// CO5300 QSPI command framing, as in the BSP's brightness function: 0x02 opcode in the
// top byte, DCS command in bits 15..8.
static esp_err_t panel_cmd(uint8_t cmd, const uint8_t *param, size_t len)
{
    esp_lcd_panel_io_handle_t io = bsp_display_get_panel_io();
    if (!io) return ESP_ERR_INVALID_STATE;
    const int lcd_cmd = (int)((0x02u << 24) | ((uint32_t)cmd << 8));
    return esp_lcd_panel_io_tx_param(io, lcd_cmd, param, len);
}

void board_display_brightness(int pct)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    s_brightness = pct;
    const uint8_t v = (uint8_t)(pct * 255 / 100);
    panel_cmd(0x51, &v, 1);
}

void board_display_flip(bool flipped)
{
    // 180 degrees = mirror both axes in the panel and the touch controller, so LVGL keeps
    // drawing in its normal orientation at no CPU cost. UNVERIFIED on hardware: the
    // CST820 variant uses a 16 px x-gap that may need moving to the other side.
    esp_lcd_panel_handle_t panel = bsp_display_get_panel();
    esp_lcd_touch_handle_t tp = (esp_lcd_touch_handle_t)bsp_display_get_touch();
    if (panel) esp_lcd_panel_mirror(panel, flipped, flipped);
    if (tp) {
        esp_lcd_touch_set_mirror_x(tp, flipped);
        esp_lcd_touch_set_mirror_y(tp, flipped);
    }
}

void board_display_sleep(bool sleep)
{
    if (sleep) {
        const uint8_t zero = 0;
        panel_cmd(0x51, &zero, 1);  // brightness 0 first: no flash
        panel_cmd(0x28, NULL, 0);   // DISPOFF
        panel_cmd(0x10, NULL, 0);   // SLPIN
        vTaskDelay(pdMS_TO_TICKS(5));
    } else {
        panel_cmd(0x11, NULL, 0);   // SLPOUT
        vTaskDelay(pdMS_TO_TICKS(120));
        panel_cmd(0x29, NULL, 0);   // DISPON
        board_display_brightness(s_brightness);
    }
}
