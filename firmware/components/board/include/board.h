// Board layer for the Waveshare ESP32-S3-Touch-AMOLED-1.8 (V2).
//
// Pin facts and their sources: docs/hardware.md. Everything that is not the display
// or touch lives here: IO expander, PMIC, IMU, RTC, speaker, button polling.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "kt/chime.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

// TCA9554 pins, docs/hardware.md "TCA9554 IO expander". [SCH] pin table.
#define BOARD_EXIO_LCD_RESET 0  // out
#define BOARD_EXIO_DSI_PWR_EN 1 // out, display power
#define BOARD_EXIO_TP_RESET 2   // out
#define BOARD_EXIO_RTC_INT 3    // in, active low
#define BOARD_EXIO_PWR_KEY 4    // in, SYS_OUT, high = PWR pressed
#define BOARD_EXIO_AXP_IRQ 5    // in, active low
#define BOARD_EXIO_IMU_INT1 6   // in
#define BOARD_EXIO_SD_CS 7      // out

#define BOARD_BOOT_GPIO GPIO_NUM_0  // low = pressed

#define BOARD_I2C_ADDR_EXPANDER 0x20
#define BOARD_I2C_ADDR_TOUCH_CST820 0x15
#define BOARD_I2C_ADDR_TOUCH_FT3168 0x38
#define BOARD_I2C_ADDR_ES8311 0x18
#define BOARD_I2C_ADDR_AXP2101 0x34
#define BOARD_I2C_ADDR_PCF85063 0x51
#define BOARD_I2C_ADDR_QMI8658 0x6B

// ---- Bring-up ---------------------------------------------------------------------

// I2C bus, IO expander (resets released, display power on), PMIC, RTC, IMU. Each part
// that fails is logged and reported by board_init_report(); init carries on.
esp_err_t board_init(void);

typedef struct {
    esp_err_t expander, pmic, rtc, imu, audio;
} board_init_report_t;
const board_init_report_t *board_init_report(void);

// Display + touch + LVGL (via the BSP). Call after board_init().
lv_display_t *board_display_start(void);

i2c_master_bus_handle_t board_i2c(void);

// Probe every 7-bit address; fills `found` and returns the count.
int board_i2c_scan(uint8_t *found, int max);

// ---- IO expander ------------------------------------------------------------------

// One I2C read of all eight expander pins (bit n = EXIOn level).
esp_err_t board_exio_read(uint8_t *levels);
esp_err_t board_exio_write(uint8_t pin, bool level);

// ---- Display ----------------------------------------------------------------------

void board_display_brightness(int pct);  // 0..100 (CO5300 0x51)
void board_display_sleep(bool sleep);    // DISPOFF+SLPIN / SLPOUT+DISPON
void board_display_flip(bool flipped);   // 180 degrees via panel + touch mirroring

// ---- PMIC (AXP2101) ---------------------------------------------------------------

typedef struct {
    bool ok;               // fresh VBUS and charge status
    bool charger_verified;
    bool vbus;
    bool battery;
    bool charging;
    bool charge_done;
    int charger_state;   // raw AXP2101 state (0 tri, 1 pre, 2 CC, 3 CV, 4 done, 5 stop)
    int battery_pct;     // fuel gauge, -1 if unknown
    int battery_mv;
    int vbus_mv;
    int sys_mv;
    int charge_ma_set;   // constant-current setting read back from the PMIC
    int charge_mv_set;   // target voltage read back
} board_pmic_status_t;

esp_err_t board_pmic_init(void);
void board_pmic_log_defaults(void);
void board_pmic_status(board_pmic_status_t *out, bool verify_config);

enum {
    BOARD_PMIC_IRQ_VBUS_IN = 1 << 0,
    BOARD_PMIC_IRQ_VBUS_OUT = 1 << 1,
    BOARD_PMIC_IRQ_PKEY_SHORT = 1 << 2,
    BOARD_PMIC_IRQ_PKEY_LONG = 1 << 3,
    BOARD_PMIC_IRQ_CHG_START = 1 << 4,
    BOARD_PMIC_IRQ_CHG_DONE = 1 << 5,
    BOARD_PMIC_IRQ_BAT_IN = 1 << 6,
    BOARD_PMIC_IRQ_BAT_OUT = 1 << 7,
};
// Read and clear the PMIC IRQ status. Returns BOARD_PMIC_IRQ_* bits.
uint32_t board_pmic_take_irqs(void);

// Full power-off. Comes back on with a PWR press (or VBUS insert: to be verified).
bool board_pmic_power_off(void);

// ---- IMU (QMI8658) ----------------------------------------------------------------

esp_err_t board_imu_init(void);
// Acceleration in g in screen axes (+x right, +y up, +z out of the screen), with the
// saved calibration offsets subtracted. Returns false on I2C error.
bool board_imu_read(float *ax, float *ay, float *az);

// Zero-offset calibration. Lay the puck flat, screen up, and keep it still: averages
// about 1.5 s of samples (blocks the caller), then stores offsets so it reads 0, 0, +1 g.
// Offsets persist in the default NVS partition (namespace "imu"). Returns
// ESP_ERR_INVALID_STATE if the puck is not flat or moved, ESP_FAIL on I2C error.
esp_err_t board_imu_calibrate_flat(void);
// Forget the stored offsets (back to raw readings).
esp_err_t board_imu_calibration_reset(void);
// Current offsets in g. Returns true if a saved calibration is in use.
bool board_imu_calibration(float *ox, float *oy, float *oz);

// ---- RTC (PCF85063) ---------------------------------------------------------------

esp_err_t board_rtc_init(void);
// UTC seconds since epoch. Returns false if the RTC lost time (oscillator-stop flag).
bool board_rtc_get(int64_t *utc_s);
// Hold and verify STOP before committing a timer in a new clock epoch.
esp_err_t board_rtc_hold(void);
esp_err_t board_rtc_set(int64_t utc_s);

// ---- Audio (ES8311 + NS4150B speaker amp) -----------------------------------------

typedef kt_note_t board_note_t;  // core/include/kt/chime.h

esp_err_t board_audio_init(void);
// Replace whatever is playing. Notes are copied (max 32).
void board_audio_play(const board_note_t *notes, size_t count, int volume);
void board_audio_stop(void);

// ---- Input polling ----------------------------------------------------------------

typedef enum {
    BOARD_EV_PWR_SHORT,
    BOARD_EV_PWR_LONG,
    BOARD_EV_BOOT_SHORT,
    BOARD_EV_BOOT_LONG,
    BOARD_EV_VBUS_IN,
    BOARD_EV_VBUS_OUT,
    BOARD_EV_CHARGE_START,
    BOARD_EV_CHARGE_DONE,
    BOARD_EV_PMIC_PKEY_SHORT,  // the AXP2101's own key detection (diagnostic)
    BOARD_EV_PMIC_PKEY_LONG,
} board_event_type_t;

typedef struct {
    board_event_type_t type;
    int64_t at_us;        // esp_timer time of detection
} board_event_t;

#define BOARD_PWR_LONG_MS 1500
#define BOARD_BOOT_LONG_MS 1000

// Start the polling task (expander + BOOT GPIO + PMIC IRQ).
esp_err_t board_input_start(uint32_t poll_ms);
void board_input_set_poll_ms(uint32_t poll_ms);
bool board_input_get(board_event_t *ev, TickType_t wait);

typedef struct {
    bool pwr, boot, axp_irq, imu_int1, rtc_int;
    uint8_t exio;
    uint32_t polls;
    uint32_t i2c_errors;
} board_input_raw_t;
void board_input_raw(board_input_raw_t *out);

const char *board_event_name(board_event_type_t t);

#ifdef __cplusplus
}
#endif
