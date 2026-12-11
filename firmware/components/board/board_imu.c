// QMI8658 accelerometer, minimal register driver.
//
// Zero-offset calibration (board_imu_calibrate_flat) is stored in the default NVS
// partition, namespace "imu", so it survives reflashing and re-provisioning (which only
// writes the `puck` partition) and stays apart from timer state (namespace "kt").
//
// Register addresses cross-checked against SensorLib's QMI8658Constants.h (shipped in
// Waveshare's repo) and the QMI8658A datasheet. Its INT1 goes to EXIO6, which cannot
// wake the ESP32 (docs/hardware.md), so motion is detected in software from polled
// samples and the gyro stays off.

#include <math.h>
#include <string.h>

#include "board.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "imu";

#define REG_WHO_AM_I 0x00
#define REG_CTRL1 0x02
#define REG_CTRL2 0x03
#define REG_CTRL7 0x08
#define REG_AX_L 0x35
#define REG_RESET 0x60

#define WHO_AM_I_VALUE 0x05
#define RESET_CMD 0xB0

#define CTRL1_ADDR_AI 0x40       // auto-increment, little endian
#define CTRL2_AFS_4G (0x1 << 4)  // +/-4 g, 8192 LSB/g
#define CTRL2_AODR_LP_21HZ 0x0D  // accelerometer-only low-power 21 Hz
#define CTRL7_AEN 0x01

#define CAL_NS "imu"
#define CAL_KEY "off2"  // v2: screen axes ("off" held chip-axis offsets)
#define CAL_SAMPLES 32
#define CAL_PERIOD_MS 50       // a bit slower than the 21 Hz ODR: no repeated samples
#define CAL_MAX_TILT_G 0.25f   // x/y must be near 0 and z near +1 to count as flat
#define CAL_MAX_RANGE_G 0.08f  // max spread per axis while sampling: "kept still"

static i2c_master_dev_handle_t s_dev;
static bool s_ok;
static float s_off[3];
static bool s_cal;

static void cal_load(void);

static esp_err_t wr(uint8_t reg, uint8_t val)
{
    const uint8_t buf[2] = {reg, val};
    return i2c_master_transmit(s_dev, buf, 2, 50);
}

static esp_err_t rd(uint8_t reg, uint8_t *data, size_t len)
{
    return i2c_master_transmit_receive(s_dev, &reg, 1, data, len, 50);
}

esp_err_t board_imu_init(void)
{
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = BOARD_I2C_ADDR_QMI8658,
        .scl_speed_hz = 400000,
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(board_i2c(), &cfg, &s_dev), TAG, "add device");

    uint8_t id = 0;
    ESP_RETURN_ON_ERROR(rd(REG_WHO_AM_I, &id, 1), TAG, "WHO_AM_I read");
    if (id != WHO_AM_I_VALUE) {
        ESP_LOGE(TAG, "WHO_AM_I 0x%02x, expected 0x%02x", id, WHO_AM_I_VALUE);
        return ESP_ERR_NOT_FOUND;
    }

    ESP_RETURN_ON_ERROR(wr(REG_RESET, RESET_CMD), TAG, "reset");
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_ERROR(wr(REG_CTRL1, CTRL1_ADDR_AI), TAG, "ctrl1");
    ESP_RETURN_ON_ERROR(wr(REG_CTRL2, CTRL2_AFS_4G | CTRL2_AODR_LP_21HZ), TAG, "ctrl2");
    ESP_RETURN_ON_ERROR(wr(REG_CTRL7, CTRL7_AEN), TAG, "ctrl7");
    vTaskDelay(pdMS_TO_TICKS(50));

    s_ok = true;
    cal_load();
    ESP_LOGI(TAG, "QMI8658 ok (accel +/-4g, LP 21 Hz)");
    return ESP_OK;
}

static bool read_raw(float a[3])
{
    if (!s_ok) return false;
    uint8_t b[6];
    if (rd(REG_AX_L, b, sizeof b) != ESP_OK) return false;
    const float scale = 1.0f / 8192.0f;
    float s[3];  // chip axes
    for (int i = 0; i < 3; i++) s[i] = (float)(int16_t)(b[2 * i] | (b[2 * i + 1] << 8)) * scale;
    // Report in screen axes: +x right, +y up (toward the top of the UI), +z out of the
    // screen. Measured on hardware (2026-11-28): screen-up read chip z = -1 g, upright read
    // chip x = +1 g, upside down chip x = -1 g. Chip y = right follows from the chip's
    // right-handed frame (not measured; nothing uses x yet).
    a[0] = s[1];
    a[1] = s[0];
    a[2] = -s[2];
    return true;
}

bool board_imu_read(float *ax, float *ay, float *az)
{
    float a[3];
    if (!read_raw(a)) return false;
    *ax = a[0] - s_off[0];
    *ay = a[1] - s_off[1];
    *az = a[2] - s_off[2];
    return true;
}

// ---- calibration ------------------------------------------------------------------

// Never erases NVS: if the partition needs erasing, that is the timer app's call (it
// holds timer state). Calibration is then just unavailable.
static esp_err_t cal_open(nvs_open_mode_t mode, nvs_handle_t *h)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_OK) err = nvs_open(CAL_NS, mode, h);
    return err;
}

static void cal_load(void)
{
    nvs_handle_t h;
    esp_err_t err = cal_open(NVS_READONLY, &h);
    if (err == ESP_OK) {
        float off[3];
        size_t len = sizeof off;
        err = nvs_get_blob(h, CAL_KEY, off, &len);
        nvs_close(h);
        if (err == ESP_OK && len == sizeof off) {
            memcpy(s_off, off, sizeof off);
            s_cal = true;
            ESP_LOGI(TAG, "calibration offsets %+.3f %+.3f %+.3f g", s_off[0], s_off[1], s_off[2]);
            return;
        }
    }
    if (err != ESP_ERR_NVS_NOT_FOUND) ESP_LOGW(TAG, "no calibration loaded: %s", esp_err_to_name(err));
}

static esp_err_t cal_store(const float off[3])
{
    nvs_handle_t h;
    esp_err_t err = cal_open(NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = off ? nvs_set_blob(h, CAL_KEY, off, 3 * sizeof(float)) : nvs_erase_key(h, CAL_KEY);
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;  // reset with nothing saved
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t board_imu_calibrate_flat(void)
{
    if (!s_ok) return ESP_FAIL;
    float sum[3] = {0}, lo[3] = {9, 9, 9}, hi[3] = {-9, -9, -9};
    for (int n = 0; n < CAL_SAMPLES; n++) {
        float a[3];
        if (!read_raw(a)) return ESP_FAIL;
        for (int i = 0; i < 3; i++) {
            sum[i] += a[i];
            if (a[i] < lo[i]) lo[i] = a[i];
            if (a[i] > hi[i]) hi[i] = a[i];
        }
        vTaskDelay(pdMS_TO_TICKS(CAL_PERIOD_MS));
    }
    const float m[3] = {sum[0] / CAL_SAMPLES, sum[1] / CAL_SAMPLES, sum[2] / CAL_SAMPLES};
    const bool flat = fabsf(m[0]) < CAL_MAX_TILT_G && fabsf(m[1]) < CAL_MAX_TILT_G &&
                      fabsf(m[2] - 1.0f) < CAL_MAX_TILT_G;
    const bool still = hi[0] - lo[0] < CAL_MAX_RANGE_G && hi[1] - lo[1] < CAL_MAX_RANGE_G &&
                       hi[2] - lo[2] < CAL_MAX_RANGE_G;
    if (!flat || !still) {
        ESP_LOGW(TAG, "calibration rejected: mean %+.3f %+.3f %+.3f g, %s", m[0], m[1], m[2],
                 !flat ? "not flat screen-up" : "moved");
        return ESP_ERR_INVALID_STATE;
    }
    const float off[3] = {m[0], m[1], m[2] - 1.0f};
    const esp_err_t err = cal_store(off);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "calibration not saved: %s", esp_err_to_name(err));
        return err;
    }
    memcpy(s_off, off, sizeof off);
    s_cal = true;
    ESP_LOGI(TAG, "calibrated: offsets %+.3f %+.3f %+.3f g", off[0], off[1], off[2]);
    return ESP_OK;
}

esp_err_t board_imu_calibration_reset(void)
{
    const esp_err_t err = cal_store(NULL);
    if (err != ESP_OK) return err;
    memset(s_off, 0, sizeof s_off);
    s_cal = false;
    ESP_LOGI(TAG, "calibration cleared");
    return ESP_OK;
}

bool board_imu_calibration(float *ox, float *oy, float *oz)
{
    *ox = s_off[0];
    *oy = s_off[1];
    *oz = s_off[2];
    return s_cal;
}
