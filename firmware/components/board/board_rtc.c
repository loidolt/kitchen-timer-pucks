// PCF85063 RTC, minimal register driver. The RTC holds UTC.
//
// Registers per the PCF85063A datasheet, cross-checked against SensorLib's
// PCF85063Constants.h. Seconds register bit 7 is the oscillator-stop flag (OS): set
// when the clock stopped (battery removed), meaning the time cannot be trusted.

#include "board.h"
#include "esp_check.h"
#include "esp_log.h"

static const char *TAG = "rtc";

#define REG_CTRL1 0x00
#define REG_SECONDS 0x04
#define SECONDS_OS 0x80
#define CTRL1_STOP 0x20
#define CTRL1_12H 0x02

static i2c_master_dev_handle_t s_dev;
static bool s_ok;

static uint8_t bcd2bin(uint8_t v) { return (uint8_t)((v >> 4) * 10 + (v & 0x0F)); }
static uint8_t bin2bcd(int v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

// Howard Hinnant's days_from_civil / civil_from_days: no time zone involvement.
static int64_t days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const int yoe = y - era * 400;
    const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int64_t)era * 146097 + doe - 719468;
}

static void civil_from_days(int64_t z, int *y, int *m, int *d)
{
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const int doe = (int)(z - era * 146097);
    const int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp + (mp < 10 ? 3 : -9);
    *y = (int)(yoe + era * 400) + (*m <= 2);
}

esp_err_t board_rtc_init(void)
{
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = BOARD_I2C_ADDR_PCF85063,
        .scl_speed_hz = 400000,
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(board_i2c(), &cfg, &s_dev), TAG, "add device");

    uint8_t reg = REG_CTRL1, ctrl1 = 0;
    ESP_RETURN_ON_ERROR(i2c_master_transmit_receive(s_dev, &reg, 1, &ctrl1, 1, 50), TAG, "read ctrl1");
    // Make sure the clock runs in 24 h mode.
    if (ctrl1 & (CTRL1_STOP | CTRL1_12H)) {
        const uint8_t buf[2] = {REG_CTRL1, (uint8_t)(ctrl1 & ~(CTRL1_STOP | CTRL1_12H))};
        ESP_RETURN_ON_ERROR(i2c_master_transmit(s_dev, buf, 2, 50), TAG, "write ctrl1");
    }
    s_ok = true;
    int64_t t;
    const bool valid = board_rtc_get(&t);
    ESP_LOGI(TAG, "PCF85063 ok, time %s (%lld)", valid ? "valid" : "LOST", (long long)t);
    return ESP_OK;
}

bool board_rtc_get(int64_t *utc_s)
{
    *utc_s = 0;
    if (!s_ok) return false;
    uint8_t reg = REG_SECONDS, b[7];
    if (i2c_master_transmit_receive(s_dev, &reg, 1, b, sizeof b, 50) != ESP_OK) return false;

    const int sec = bcd2bin(b[0] & 0x7F);
    const int min = bcd2bin(b[1] & 0x7F);
    const int hour = bcd2bin(b[2] & 0x3F);
    const int day = bcd2bin(b[3] & 0x3F);
    const int month = bcd2bin(b[5] & 0x1F);
    const int year = 2000 + bcd2bin(b[6]);

    *utc_s = days_from_civil(year, month, day) * 86400 + hour * 3600 + min * 60 + sec;
    // Anything before 2025 means the RTC was never set.
    return !(b[0] & SECONDS_OS) && year >= 2025;
}

esp_err_t board_rtc_set(int64_t utc_s)
{
    if (!s_ok) return ESP_ERR_INVALID_STATE;
    int64_t days = utc_s / 86400;
    int rem = (int)(utc_s % 86400);
    if (rem < 0) {
        rem += 86400;
        days--;
    }
    int y, m, d;
    civil_from_days(days, &y, &m, &d);
    if (y < 2000 || y > 2099) return ESP_ERR_INVALID_ARG;
    const int weekday = (int)((days + 4) % 7);  // 1970-01-01 was a Thursday
    const uint8_t buf[8] = {
        REG_SECONDS,
        bin2bcd(rem % 60),  // writing seconds also clears OS
        bin2bcd((rem / 60) % 60),
        bin2bcd(rem / 3600),
        bin2bcd(d),
        (uint8_t)weekday,
        bin2bcd(m),
        bin2bcd(y - 2000),
    };
    return i2c_master_transmit(s_dev, buf, sizeof buf, 50);
}
