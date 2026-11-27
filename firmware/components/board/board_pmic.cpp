// AXP2101 PMIC via XPowersLib (C++), exposed as a C API.
//
// Charging is configured for a 200 mAh LiPo (docs/plan.md "Decisions so far"):
//   constant current 100 mA (0.5C), precharge 25 mA, termination 25 mA, 4.20 V.
// Settings we are not sure of are marked UNSURE and listed in the README checklist.

#include <string.h>

#include "board.h"
#include "esp_check.h"
#include "esp_log.h"

#define XPOWERS_CHIP_AXP2101
#include "XPowersLib.h"

static const char *TAG = "pmic";

static XPowersPMU s_pmu;
static i2c_master_dev_handle_t s_dev;
static bool s_ok;

static int pmic_read(uint8_t addr, uint8_t reg, uint8_t *data, uint8_t len)
{
    (void)addr;
    return i2c_master_transmit_receive(s_dev, &reg, 1, data, len, 50) == ESP_OK ? 0 : -1;
}

static int pmic_write(uint8_t addr, uint8_t reg, uint8_t *data, uint8_t len)
{
    (void)addr;
    uint8_t buf[16];
    if (len + 1 > (int)sizeof(buf)) return -1;
    buf[0] = reg;
    memcpy(buf + 1, data, len);
    return i2c_master_transmit(s_dev, buf, len + 1, 50) == ESP_OK ? 0 : -1;
}

static int charge_ma_from_reg(int opt)
{
    // XPOWERS_AXP2101_CHG_CUR_* encoding: 0..3 = 0/25/50/75, then 100..200 step 25,
    // then 300..1000 step 100.
    if (opt <= 3) return opt * 25;
    if (opt <= XPOWERS_AXP2101_CHG_CUR_200MA) return 100 + (opt - XPOWERS_AXP2101_CHG_CUR_100MA) * 25;
    return 300 + (opt - XPOWERS_AXP2101_CHG_CUR_300MA) * 100;
}

static int charge_mv_from_reg(int opt)
{
    switch (opt) {
    case XPOWERS_AXP2101_CHG_VOL_4V: return 4000;
    case XPOWERS_AXP2101_CHG_VOL_4V1: return 4100;
    case XPOWERS_AXP2101_CHG_VOL_4V2: return 4200;
    case XPOWERS_AXP2101_CHG_VOL_4V35: return 4350;
    case XPOWERS_AXP2101_CHG_VOL_4V4: return 4400;
    default: return -1;
    }
}

extern "C" esp_err_t board_pmic_init(void)
{
    i2c_device_config_t cfg = {};
    cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    cfg.device_address = BOARD_I2C_ADDR_AXP2101;
    cfg.scl_speed_hz = 400000;
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(board_i2c(), &cfg, &s_dev), TAG, "add device");

    if (!s_pmu.begin(BOARD_I2C_ADDR_AXP2101, pmic_read, pmic_write)) {
        ESP_LOGE(TAG, "AXP2101 not responding");
        return ESP_ERR_NOT_FOUND;
    }

    // ---- Charger: conservative for a 200 mAh cell -------------------------------
    // The board has no battery thermistor; with TS sensing on, charging misbehaves
    // (Waveshare's own example says so).
    s_pmu.disableTSPinMeasure();
    s_pmu.setPrechargeCurr(XPOWERS_AXP2101_PRECHARGE_25MA);
    s_pmu.setChargerConstantCurr(XPOWERS_AXP2101_CHG_CUR_100MA);
    s_pmu.setChargerTerminationCurr(XPOWERS_AXP2101_CHG_ITERM_25MA);
    s_pmu.enableChargerTerminationLimit();
    s_pmu.setChargeTargetVoltage(XPOWERS_AXP2101_CHG_VOL_4V2);

    // Input from the dock: 100 mA charge + ~100 mA system. 500 mA limit is plenty and
    // keeps four pucks well inside one USB-C supply.
    s_pmu.setVbusCurrentLimit(XPOWERS_AXP2101_VBUS_CUR_LIM_500MA);

    // ---- Measurements ------------------------------------------------------------
    s_pmu.enableBattDetection();
    s_pmu.enableVbusVoltageMeasure();
    s_pmu.enableBattVoltageMeasure();
    s_pmu.enableSystemVoltageMeasure();
    // UNSURE: whether the fuel gauge needs explicit enabling on this chip revision.
    // Waveshare's example reads getBatteryPercent() without it; we enable it anyway.
    s_pmu.enableGauge();

    // ---- Power key ---------------------------------------------------------------
    // Firmware handles short and long (1.5 s) presses. A 10 s hold stays as the
    // hardware emergency power-off (timer state is in NVS, so nothing is lost).
    s_pmu.setPowerKeyPressOnTime(XPOWERS_POWERON_128MS);
    s_pmu.setPowerKeyPressOffTime(XPOWERS_POWEROFF_10S);

    // ---- Interrupts (AXP_IRQ -> EXIO5, polled) ----------------------------------
    s_pmu.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    s_pmu.clearIrqStatus();
    s_pmu.enableIRQ(XPOWERS_AXP2101_VBUS_INSERT_IRQ | XPOWERS_AXP2101_VBUS_REMOVE_IRQ |
                    XPOWERS_AXP2101_PKEY_SHORT_IRQ | XPOWERS_AXP2101_PKEY_LONG_IRQ |
                    XPOWERS_AXP2101_BAT_CHG_DONE_IRQ | XPOWERS_AXP2101_BAT_CHG_START_IRQ |
                    XPOWERS_AXP2101_BAT_INSERT_IRQ | XPOWERS_AXP2101_BAT_REMOVE_IRQ);

    // UNSURE (left at chip default, shown on the bring-up power page): system
    // power-down voltage, low-battery warning/shutdown thresholds, CHGLED mode, and all
    // rail voltages (DCDC/ALDO/BLDO). We do not touch the rails.

    s_ok = true;
    ESP_LOGI(TAG, "charger: %d mA CC, %d mV target, VBUS %s, batt %u mV",
             charge_ma_from_reg(s_pmu.getChargerConstantCurr()),
             charge_mv_from_reg(s_pmu.getChargeTargetVoltage()), s_pmu.isVbusIn() ? "in" : "out",
             s_pmu.getBattVoltage());
    return ESP_OK;
}

extern "C" void board_pmic_status(board_pmic_status_t *out)
{
    memset(out, 0, sizeof(*out));
    out->battery_pct = -1;
    if (!s_ok) return;
    out->ok = true;
    out->vbus = s_pmu.isVbusIn();
    out->battery = s_pmu.isBatteryConnect();
    out->charging = s_pmu.isCharging();
    out->charger_state = (int)s_pmu.getChargerStatus();
    out->charge_done = out->charger_state == XPOWERS_AXP2101_CHG_DONE_STATE;
    out->battery_pct = out->battery ? s_pmu.getBatteryPercent() : -1;
    out->battery_mv = s_pmu.getBattVoltage();
    out->vbus_mv = s_pmu.getVbusVoltage();
    out->sys_mv = s_pmu.getSystemVoltage();
    out->charge_ma_set = charge_ma_from_reg(s_pmu.getChargerConstantCurr());
    out->charge_mv_set = charge_mv_from_reg(s_pmu.getChargeTargetVoltage());
}

extern "C" uint32_t board_pmic_take_irqs(void)
{
    if (!s_ok) return 0;
    s_pmu.getIrqStatus();
    uint32_t r = 0;
    if (s_pmu.isVbusInsertIrq()) r |= BOARD_PMIC_IRQ_VBUS_IN;
    if (s_pmu.isVbusRemoveIrq()) r |= BOARD_PMIC_IRQ_VBUS_OUT;
    if (s_pmu.isPekeyShortPressIrq()) r |= BOARD_PMIC_IRQ_PKEY_SHORT;
    if (s_pmu.isPekeyLongPressIrq()) r |= BOARD_PMIC_IRQ_PKEY_LONG;
    if (s_pmu.isBatChagerStartIrq()) r |= BOARD_PMIC_IRQ_CHG_START;
    if (s_pmu.isBatChagerDoneIrq()) r |= BOARD_PMIC_IRQ_CHG_DONE;
    if (s_pmu.isBatInsertIrq()) r |= BOARD_PMIC_IRQ_BAT_IN;
    if (s_pmu.isBatRemoveIrq()) r |= BOARD_PMIC_IRQ_BAT_OUT;
    s_pmu.clearIrqStatus();
    return r;
}

extern "C" void board_pmic_power_off(void)
{
    if (!s_ok) return;
    ESP_LOGW(TAG, "power off");
    s_pmu.shutdown();
}
