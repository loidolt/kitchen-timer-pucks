// AXP2101 PMIC via XPowersLib (C++), exposed as a C API.
//
// Charging is configured for a 200 mAh LiPo (docs/plan.md "Decisions so far"):
//   constant current 100 mA (0.5C), precharge 25 mA, termination 25 mA, 4.20 V.
// Every charge setting is read back after writing; if one does not stick, charging is
// disabled and board_pmic_init() reports an error (charger_configure()).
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

// Read-modify-write one register field and read it back. Three tries.
static bool set_field(uint8_t reg, uint8_t mask, uint8_t value)
{
    for (int attempt = 0; attempt < 3; attempt++) {
        uint8_t v = 0;
        if (pmic_read(0, reg, &v, 1) != 0) continue;
        uint8_t want = (uint8_t)((v & ~mask) | (value & mask));
        if (pmic_write(0, reg, &want, 1) != 0) continue;
        if (pmic_read(0, reg, &v, 1) == 0 && (v & mask) == (value & mask)) return true;
    }
    ESP_LOGE(TAG, "reg 0x%02x: could not set field 0x%02x to 0x%02x", reg, mask, value);
    return false;
}

// Charge settings are written straight to the registers and read back, not through
// XPowersLib's setters. In the vendored copy:
//   - setChargerTerminationCurr() reads REG 63H but writes the result to REG 62H, the
//     constant-current register, so it replaces the charge current with a wrong value;
//   - setPrechargeCurr() and setChargeTargetVoltage() mask only two bits of fields that
//     are four and three bits wide, so old high bits survive.
// Field layout per the AXP2101 datasheet, matching the library's own enum ranges:
//   61H [3:0] precharge, 25 mA steps      62H [4:0] constant current (4 = 100 mA)
//   63H [4] termination on, [3:0] 25 mA steps      64H [2:0] target voltage (3 = 4.2 V)
// If any field cannot be confirmed, charging is switched off: no charge beats a wrong one.
static bool charger_configure(void)
{
    s_pmu.disableCellbatteryCharge();  // nothing flows while the settings are in flux
    bool ok = true;
    ok &= set_field(XPOWERS_AXP2101_IPRECHG_SET, 0x0F, XPOWERS_AXP2101_PRECHARGE_25MA);
    ok &= set_field(XPOWERS_AXP2101_ITERM_CHG_SET_CTRL, 0x1F, 0x10 | XPOWERS_AXP2101_CHG_ITERM_25MA);
    ok &= set_field(XPOWERS_AXP2101_CV_CHG_VOL_SET, 0x07, XPOWERS_AXP2101_CHG_VOL_4V2);
    ok &= set_field(XPOWERS_AXP2101_ICC_CHG_SET, 0x1F, XPOWERS_AXP2101_CHG_CUR_100MA);
    if (ok) {
        s_pmu.enableCellbatteryCharge();
    } else {
        s_pmu.disableCellbatteryCharge();
        ESP_LOGE(TAG, "CHARGER NOT CONFIGURED: charging disabled");
    }
    return ok;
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
    if (!s_pmu.disableTSPinMeasure()) ESP_LOGW(TAG, "TS pin measure: write failed");
    const bool charger_ok = charger_configure();

    // Input from the dock: 100 mA charge + ~100 mA system. 500 mA limit is plenty and
    // keeps four pucks well inside one USB-C supply.
    if (!s_pmu.setVbusCurrentLimit(XPOWERS_AXP2101_VBUS_CUR_LIM_500MA)) ESP_LOGW(TAG, "VBUS limit: write failed");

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
    return charger_ok ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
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
