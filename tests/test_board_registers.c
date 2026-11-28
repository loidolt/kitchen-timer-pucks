// Exercise the production RTC and PMIC drivers on a register-backed I2C bus.
#include "board.h"
#include "kt_test.h"
#include <assert.h>

int kt_test_failures, kt_test_checks;
static uint8_t rtc[256], pmic[256];
static int fail_write = -1, fail_read = -1;
static bool wrote_charger_fields_while_enabled;

i2c_master_bus_handle_t board_i2c(void) { return NULL; }

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus, const i2c_device_config_t *cfg,
                                    i2c_master_dev_handle_t *out)
{
    (void)bus;
    if (cfg->device_address == BOARD_I2C_ADDR_PCF85063) *out = rtc;
    else if (cfg->device_address == BOARD_I2C_ADDR_AXP2101) *out = pmic;
    else return ESP_ERR_NOT_FOUND;
    return ESP_OK;
}

esp_err_t i2c_master_transmit(uint8_t *device, const uint8_t *buf, size_t len, int timeout)
{
    (void)timeout;
    unsigned reg = buf[0];
    assert(len >= 2 && reg + len - 1 <= 256);
    if ((int)reg == fail_write) return ESP_FAIL;
    if (device == pmic && (pmic[0x18] & 2) &&
        (reg == 0x50 || reg == 0x16 || (reg >= 0x61 && reg <= 0x64))) wrote_charger_fields_while_enabled = true;
    memcpy(device + reg, buf + 1, len - 1);
    return ESP_OK;
}

esp_err_t i2c_master_transmit_receive(uint8_t *device, const uint8_t *addr, size_t addr_len,
                                      uint8_t *data, size_t len, int timeout)
{
    (void)timeout;
    assert(addr_len == 1 && *addr + len <= 256);
    if (*addr == fail_read) return ESP_FAIL;
    memcpy(data, device + *addr, len);
    return ESP_OK;
}

static void test_rtc_calendar_and_interrupted_set(void)
{
    int64_t got;
    const int64_t epoch = 1798135200;
    rtc[0] = 0x20;
    CHECK_EQ(board_rtc_init(), ESP_OK);
    CHECK(rtc[0] & 0x20);
    CHECK(!board_rtc_get(&got));
    CHECK_EQ(board_rtc_set(epoch), ESP_OK);
    CHECK(board_rtc_get(&got));
    CHECK_EQ(got, epoch);
    rtc[4] |= 0x80;
    CHECK(!board_rtc_get(&got));
    rtc[4] &= 0x7f;
    rtc[5] = 0x7a;
    CHECK(!board_rtc_get(&got));
    rtc[5] = 0;
    rtc[9] = 2;
    rtc[7] = 0x30;
    CHECK(!board_rtc_get(&got));
    rtc[7] = 0x28;
    CHECK(board_rtc_get(&got));
    rtc[0] |= 2;
    CHECK(!board_rtc_get(&got));
    fail_write = 4;
    CHECK(board_rtc_set(epoch) != ESP_OK);
    CHECK(rtc[0] & 0x20);
    CHECK(!board_rtc_get(&got));
    fail_write = -1;
    CHECK_EQ(board_rtc_set(epoch), ESP_OK);
    CHECK(board_rtc_get(&got));
}

static void test_charger_readbacks_and_failures(void)
{
    board_pmic_status_t status;
    pmic[3] = 0x4a;
    pmic[0] = 0x28;
    pmic[0x18] = 2;
    memset(pmic + 0x61, 0xff, 4);
    CHECK_EQ(board_pmic_init(), ESP_OK);
    CHECK(!wrote_charger_fields_while_enabled);
    CHECK_EQ(pmic[0x61] & 15, 1);
    CHECK_EQ(pmic[0x62] & 31, 4);
    CHECK_EQ(pmic[0x63] & 31, 17);
    CHECK_EQ(pmic[0x64] & 7, 3);
    CHECK_EQ(pmic[0x22] & 3, 2);
    CHECK_EQ(pmic[0x27] & 12, 12);
    board_pmic_status(&status, true);
    CHECK(status.ok && status.vbus && status.charger_verified);
    pmic[0x64] = 4;
    board_pmic_status(&status, true);
    CHECK_EQ(status.charge_mv_set, 4350);
    CHECK(!status.charger_verified);
    fail_read = 0;
    board_pmic_status(&status, true);
    CHECK(!status.ok);
    fail_read = -1;
    fail_write = 0x63;
    CHECK(board_pmic_init() != ESP_OK);
    CHECK_EQ(pmic[0x18] & 2, 0);
    board_pmic_status(&status, true);
    CHECK(!status.charger_verified);
    // An unreadable shared gauge/charge control must never trigger a write based on zero.
    fail_write = -1;
    fail_read = 0x18;
    pmic[0x18] = 0x42;
    CHECK(board_pmic_init() != ESP_OK);
    CHECK_EQ(pmic[0x18], 0x42);
    CHECK(!wrote_charger_fields_while_enabled);
}

int main(void)
{
    RUN(test_rtc_calendar_and_interrupted_set);
    RUN(test_charger_readbacks_and_failures);
    printf("%d checks, %d failures\n", kt_test_checks, kt_test_failures);
    return kt_test_failures != 0;
}
