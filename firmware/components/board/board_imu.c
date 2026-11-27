// QMI8658 accelerometer, minimal register driver.
//
// Register addresses cross-checked against SensorLib's QMI8658Constants.h (shipped in
// Waveshare's repo) and the QMI8658A datasheet. Its INT1 goes to EXIO6, which cannot
// wake the ESP32 (docs/hardware.md), so motion is detected in software from polled
// samples and the gyro stays off.

#include "board.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/task.h"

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

static i2c_master_dev_handle_t s_dev;
static bool s_ok;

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
    ESP_LOGI(TAG, "QMI8658 ok (accel +/-4g, LP 21 Hz)");
    return ESP_OK;
}

bool board_imu_read(float *ax, float *ay, float *az)
{
    if (!s_ok) return false;
    uint8_t b[6];
    if (rd(REG_AX_L, b, sizeof b) != ESP_OK) return false;
    const float scale = 1.0f / 8192.0f;
    *ax = (float)(int16_t)(b[0] | (b[1] << 8)) * scale;
    *ay = (float)(int16_t)(b[2] | (b[3] << 8)) * scale;
    *az = (float)(int16_t)(b[4] | (b[5] << 8)) * scale;
    return true;
}
