// AXP2101 PMIC via XPowersLib (C++), exposed as a C API.
//
// Charging is configured for a 200 mAh LiPo (docs/plan.md "Decisions so far"):
//   constant current 100 mA (0.5C), precharge 25 mA, termination 25 mA, 4.20 V.
// Every charge setting is read back after writing; if one does not stick, charging is
// requested off. The log distinguishes a verified disable from an unknown charger state.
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
static bool s_ok, s_charger_verified;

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
// A failed configuration takes the verified disable path below.
static bool charger_configure(void)
{
    const uint8_t enable = XPOWERS_AXP2101_CHARGE_GAUGE_WDT_CTRL;
    if (!set_field(enable, 0x02, 0)) {
        ESP_LOGE(TAG, "charger state UNKNOWN: disable could not be verified");
        return false;
    }
    // V2 has a two-wire cell. Select the fixed TS input for this board before enabling charge.
    bool ok = set_field(XPOWERS_AXP2101_TS_PIN_CTRL, 0x10, 0x10) &&
              set_field(XPOWERS_AXP2101_ADC_CHANNEL_CTRL, 0x02, 0) &&
              set_field(XPOWERS_AXP2101_INPUT_CUR_LIMIT_CTRL, 0x07, XPOWERS_AXP2101_VBUS_CUR_LIM_500MA) &&
              set_field(XPOWERS_AXP2101_IPRECHG_SET, 0x0F, XPOWERS_AXP2101_PRECHARGE_25MA) &&
              set_field(XPOWERS_AXP2101_ITERM_CHG_SET_CTRL, 0x1F, 0x10 | XPOWERS_AXP2101_CHG_ITERM_25MA) &&
              set_field(XPOWERS_AXP2101_CV_CHG_VOL_SET, 0x07, XPOWERS_AXP2101_CHG_VOL_4V2) &&
              set_field(XPOWERS_AXP2101_ICC_CHG_SET, 0x1F, XPOWERS_AXP2101_CHG_CUR_100MA) &&
              set_field(enable, 0x02, 0x02);
    if (!ok) {
        bool off = set_field(enable, 0x02, 0);
        ESP_LOGE(TAG, "charger configuration failed: %s", off ? "verified OFF" : "state UNKNOWN");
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

    s_charger_verified = charger_configure();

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
    const bool key_ok = set_field(XPOWERS_AXP2101_IRQ_OFF_ON_LEVEL_CTRL, 0x0F,
                                  (XPOWERS_POWEROFF_10S << 2) | XPOWERS_POWERON_128MS) &&
                        set_field(XPOWERS_AXP2101_PWROFF_EN, 0x03, 0x02);

    // ---- Interrupts (AXP_IRQ -> EXIO5, polled) ----------------------------------
    s_pmu.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    s_pmu.clearIrqStatus();
    s_pmu.enableIRQ(XPOWERS_AXP2101_VBUS_INSERT_IRQ | XPOWERS_AXP2101_VBUS_REMOVE_IRQ |
                    XPOWERS_AXP2101_PKEY_SHORT_IRQ | XPOWERS_AXP2101_PKEY_LONG_IRQ |
                    XPOWERS_AXP2101_BAT_CHG_DONE_IRQ | XPOWERS_AXP2101_BAT_CHG_START_IRQ |
                    XPOWERS_AXP2101_BAT_INSERT_IRQ | XPOWERS_AXP2101_BAT_REMOVE_IRQ);

    // UNSURE (left at chip default, logged by bring-up): system
    // power-down voltage, low-battery warning/shutdown thresholds, CHGLED mode, and all
    // rail voltages (DCDC/ALDO/BLDO). We do not touch the rails.

    s_ok = true;
    if (s_charger_verified) ESP_LOGI(TAG, "charger verified: 100 mA CC, 4200 mV target");
    return s_charger_verified && key_ok ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

extern "C" void board_pmic_status(board_pmic_status_t *out, bool verify_config)
{
    memset(out, 0, sizeof(*out));
    out->battery_pct = -1;
    if (!s_ok) return;
    uint8_t status[2], adc[8], fields[4];
    if (pmic_read(0, XPOWERS_AXP2101_STATUS1, status, sizeof status) != 0) return;
    out->ok = true;
    out->vbus = (status[0] & 0x20) && !(status[1] & 0x08);
    out->battery = status[0] & 0x08;
    out->charging = (status[1] >> 5) == 1;
    out->charger_state = status[1] & 7;
    out->charge_done = out->charger_state == XPOWERS_AXP2101_CHG_DONE_STATE;
    if (out->battery) {
        int pct = s_pmu.readRegister(XPOWERS_AXP2101_BAT_PERCENT_DATA);
        if (pct >= 0 && pct <= 100) out->battery_pct = pct;
    }
    if (pmic_read(0, XPOWERS_AXP2101_ADC_DATA_RELUST0, adc, sizeof adc) == 0) {
        if (out->battery) out->battery_mv = ((adc[0] & 0x1f) << 8) | adc[1];
        if (out->vbus) out->vbus_mv = ((adc[4] & 0x3f) << 8) | adc[5];
        out->sys_mv = ((adc[6] & 0x3f) << 8) | adc[7];
    }
    // Qualify the Power page from current readbacks, including charger enable.
    out->charge_ma_set = out->charge_mv_set = -1;
    uint8_t enable, ts, limit, channels;
    if (!verify_config) {
        out->charger_verified = s_charger_verified;
        return;
    }
    if (pmic_read(0, XPOWERS_AXP2101_IPRECHG_SET, fields, sizeof fields) != 0) return;
    out->charge_ma_set = charge_ma_from_reg(fields[1] & 0x1f);
    out->charge_mv_set = charge_mv_from_reg(fields[3] & 7);
    out->charger_verified = s_charger_verified && (fields[0] & 15) == 1 &&
        (fields[2] & 31) == 0x11 && out->charge_ma_set == 100 && out->charge_mv_set == 4200 &&
        pmic_read(0, XPOWERS_AXP2101_CHARGE_GAUGE_WDT_CTRL, &enable, 1) == 0 && (enable & 2) &&
        pmic_read(0, XPOWERS_AXP2101_TS_PIN_CTRL, &ts, 1) == 0 && (ts & 0x10) &&
        pmic_read(0, XPOWERS_AXP2101_ADC_CHANNEL_CTRL, &channels, 1) == 0 && !(channels & 2) &&
        pmic_read(0, XPOWERS_AXP2101_INPUT_CUR_LIMIT_CTRL, &limit, 1) == 0 &&
        (limit & 7) == XPOWERS_AXP2101_VBUS_CUR_LIM_500MA;
}

extern "C" void board_pmic_log_defaults(void)
{
    if (!s_ok) return;
    // Read-only diagnostics for Phase 0. Register ranges are in docs/hardware.md.
    const uint8_t registers[] = {0x14, 0x1a, 0x24, 0x69, 0x80, 0x82, 0x83, 0x84, 0x85, 0x86,
                                 0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a};
    for (uint8_t reg : registers) {
        uint8_t value;
        if (pmic_read(0, reg, &value, 1) == 0) ESP_LOGI(TAG, "default reg %02x = %02x", reg, value);
        else ESP_LOGW(TAG, "default reg %02x unavailable", reg);
    }
}

extern "C" uint32_t board_pmic_take_irqs(void)
{
    if (!s_ok) return 0;
    uint8_t irq[3];
    if (pmic_read(0, XPOWERS_AXP2101_INTSTS1, irq, sizeof irq) != 0 ||
        pmic_write(0, XPOWERS_AXP2101_INTSTS1, irq, sizeof irq) != 0) return 0;
    const uint32_t flags = irq[0] | (uint32_t)irq[1] << 8 | (uint32_t)irq[2] << 16;
    uint32_t r = 0;
    if (flags & XPOWERS_AXP2101_VBUS_INSERT_IRQ) r |= BOARD_PMIC_IRQ_VBUS_IN;
    if (flags & XPOWERS_AXP2101_VBUS_REMOVE_IRQ) r |= BOARD_PMIC_IRQ_VBUS_OUT;
    if (flags & XPOWERS_AXP2101_PKEY_SHORT_IRQ) r |= BOARD_PMIC_IRQ_PKEY_SHORT;
    if (flags & XPOWERS_AXP2101_PKEY_LONG_IRQ) r |= BOARD_PMIC_IRQ_PKEY_LONG;
    if (flags & XPOWERS_AXP2101_BAT_CHG_START_IRQ) r |= BOARD_PMIC_IRQ_CHG_START;
    if (flags & XPOWERS_AXP2101_BAT_CHG_DONE_IRQ) r |= BOARD_PMIC_IRQ_CHG_DONE;
    if (flags & XPOWERS_AXP2101_BAT_INSERT_IRQ) r |= BOARD_PMIC_IRQ_BAT_IN;
    if (flags & XPOWERS_AXP2101_BAT_REMOVE_IRQ) r |= BOARD_PMIC_IRQ_BAT_OUT;
    return r;
}

extern "C" bool board_pmic_power_off(void)
{
    if (!s_ok) return false;
    ESP_LOGW(TAG, "power off");
    return s_pmu.setRegisterBit(XPOWERS_AXP2101_COMMON_CONFIG, 0);
}
