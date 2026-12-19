# Hardware reference: Waveshare ESP32-S3-Touch-AMOLED-1.8 (SKU 29957)

Every pin below cites its source. Where sources disagree or say nothing, it is marked
**VERIFY** and gets an item in the [Phase 0 hardware checklist](hardware-test.md#phase-0-bring-up-app-firmwarebringup).

## Sources

| Tag | Source | Version / date read |
|-----|--------|---------------------|
| [SCH] | Schematic PDF, `https://files.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.8/ESP32-S3-Touch-AMOLED-1.8.pdf` — pin table (top right), "KEYS", "I/O Extensions", "AXP2101", "6/9-Axis" blocks | read 2026-11-27 |
| [BSP] | Espressif registry component `waveshare/esp32_s3_touch_amoled_1_8` v2.0.3, `include/bsp/esp32_s3_touch_amoled_1_8.h` and `esp32_s3_touch_amoled_1_8.c` | v2.0.3 |
| [ARD] | `waveshareteam/ESP32-S3-Touch-AMOLED-1.8` repo, `examples/arduino-v2/libraries/Mylibrary/pin_config.h` | commit 01fd320 (2026-11-18) |
| [PMU] | same repo, `examples/esp-idf/90_axp2101_pmu/main/port_axp2101.cpp` (vendored XPowersLib) | commit 01fd320 |
| [DOCS] | `https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.8`, sections "Version Compatibility Notes", "Onboard Resources" | read 2026-11-27 |

## Register references

- Charger enable and gauge share 18h. Charge current, precharge, termination and target voltage occupy 61h–64h. The V2 two-wire pack uses fixed TS input (50h bit 4), with TS ADC measurement off (30h bit 1). The input limit is in 16h and the power-key controls are in 22h and 27h. For the read-only boot dump, 14h/1Ah/24h/69h describe system voltage, warning thresholds, power-down voltage and CHGLED. The DCDC and LDO blocks start at 80h and 90h. [AXP2101 datasheet, register map](https://files.waveshare.com/wiki/common/X-power-AXP2101_SWcharge_V1.0.pdf)
- Control_1 holds STOP and the hour format. Calendar registers 04h–0Ah contain the oscillator-stop flag and BCD date/time. [PCF85063A datasheet, registers and STOP function](https://www.nxp.com/docs/en/data-sheet/PCF85063A.pdf)
- The IMU driver uses WHO_AM_I (00h), CTRL1/2/7 (02h/03h/08h), the accelerometer output beginning at 35h and RESET (60h). [QMI8658A datasheet, register tables](https://files.waveshare.com/wiki/common/QMI8658A_Datasheet_Rev_A.pdf)
- IMU axes (measured 2026-11-28): lying screen-up reads chip z = −1 g, held upright (top of the UI up) reads chip x = +1 g, upside down chip x = −1 g. The driver reports screen axes instead: +x right (chip y, from the chip's right-handed frame, not measured), +y up (chip x), +z out of the screen (−chip z). So screen-up is z = +1 g and upright is y = +1 g. An optional flat zero-offset calibration (bring-up IMU page) is stored in NVS namespace `imu`, key `off2`, and subtracted in the driver.

## Board revision

[DOCS] lists two versions, identified by a label on the back:

- **V1**: SH8601 display driver, FT3168 touch. Discontinued.
- **V2**: CO5300 display driver, CST820 touch. Shipping since 2026-05-30.

The brief says CO5300 + CST820, so we target **V2**. [BSP] probes the touch chip at runtime
(CST816S driver at 0x15, which also drives CST820, else FT5x06 driver at 0x38 for FT3168) and
applies a 0x10 X-gap to the panel when the CST8xx is found. We keep that probe.

## ESP32-S3 GPIOs

| GPIO | Function | Source |
|------|----------|--------|
| 0 | BOOT button (Key1), 10 kΩ pull-up, **low = pressed**. Strapping pin: held at reset → download mode | [SCH] KEYS |
| 1 | SD MOSI / CMD | [SCH] table, [BSP] `BSP_SD_CMD` |
| 2 | SD SCK / CLK | [SCH], [BSP] |
| 3 | SD MISO / D0 | [SCH], [BSP] |
| 4 | LCD QSPI SIO0 | [SCH], [BSP] `BSP_LCD_DATA0`, [ARD] |
| 5 | LCD QSPI SIO1 | [SCH], [BSP], [ARD] |
| 6 | LCD QSPI SIO2 | [SCH], [BSP], [ARD] |
| 7 | LCD QSPI SIO3 | [SCH], [BSP], [ARD] |
| 8 | I2S DSDIN (ESP → codec, speaker data) | [SCH], [BSP] `BSP_I2S_DOUT` |
| 9 | I2S SCLK (BCLK) | [SCH], [BSP], [ARD] |
| 10 | I2S ASDOUT (codec → ESP, mic data) | [SCH], [BSP] `BSP_I2S_DSIN` |
| 11 | LCD QSPI SCL | [SCH], [BSP] `BSP_LCD_PCLK`, [ARD] |
| 12 | LCD CS | [SCH], [BSP], [ARD] |
| 13 | LCD TE (tearing effect) | [SCH] table. Not used by [BSP] |
| 14 | I2C SCL (shared: touch, RTC, IMU, PMIC, codec, expander) | [SCH], [BSP], [ARD] |
| 15 | I2C SDA (shared) | [SCH], [BSP], [ARD] |
| 16 | I2S MCLK | [SCH], [BSP], [ARD] |
| 17 | Free, on header | [SCH] table "OUT" column |
| 18 | Free, on header | [SCH] table "OUT" column |
| 19 / 20 | USB D− / D+ | [SCH] |
| 21 | Touch INT (TP_INT) | [SCH], [BSP] `BSP_LCD_TOUCH_INT`, [ARD] |
| 43 / 44 | UART0 TX / RX, on header | [SCH] |
| 45 | I2S LRCK (WS) | [SCH], [BSP], [ARD] |
| 46 | Speaker amp enable (PA_CTRL, NS4150B) | [SCH], [BSP] `BSP_POWER_AMP_IO`, [ARD] `PA` |

ESP32-S3 RTC-capable GPIOs (deep-sleep wake) are 0–21, so GPIO0, 17, 18 and 21 can wake
the chip from deep sleep.

## TCA9554 IO expander (I2C 0x20) pins

Address 0x20: A0/A1/A2 tied low [SCH] "I/O Extensions"; [BSP] `ESP_IO_EXPANDER_I2C_TCA9554_ADDRESS_000`.

| EXIO | Function | Direction | Source |
|------|----------|-----------|--------|
| 0 | LCD_RESET | out | [SCH] table |
| 1 | DSI_PWR_EN (display power enable) | out | [SCH] table |
| 2 | TP_RESET (touch reset) | out | [SCH] table |
| 3 | RTC_INT (PCF85063 INT) | in | [SCH] table |
| 4 | SYS_OUT = **PWR button**, **high = pressed** | in | [SCH] table + KEYS block |
| 5 | AXP_IRQ (AXP2101 IRQ, 10 kΩ pull-up to VCC-RTC) | in | [SCH] table + AXP2101 block |
| 6 | QMI_INT1 (IMU interrupt 1) | in | [SCH] table + 6/9-Axis block |
| 7 | SD card CS | out | [SCH] table |

The Waveshare Arduino demos pulse EXIO0, 1, 2 (and 6 in one demo) low then high at
start-up, as resets and power enable. Driving EXIO6 as an output in that demo looks like a
demo quirk; we leave EXIO6 as an input.

**The TCA9554 `INT` output (U7 pin 13) is not connected to any ESP32 GPIO.** It has only
a 10 kΩ pull-up (R24) [SCH] "I/O Extensions". So the PWR button, PMIC IRQ, IMU interrupt
and RTC interrupt can only be read by polling the expander over I2C. None of them can wake
the ESP32 from deep sleep as the board ships.

## Buttons

- **PWR** (Key3) [SCH] KEYS: pulls AXP2101 `PWRON` low through 510 Ω. The same node drives
  a BSS138 inverter, so `SYS_OUT` (EXIO4) goes **high while pressed**. Firmware can read
  it two ways: poll EXIO4, or read the AXP2101 power-key short/long-press IRQ status
  ([PMU] enables `XPOWERS_AXP2101_PKEY_SHORT_IRQ | PKEY_LONG_IRQ`). The AXP2101 also uses
  `PWRON` to power the board on, and a long hold powers it off. The off-time is set in AXP2101
  registers, and [DOCS] says 6 s. Firmware sets it to 10 s (`board_pmic.cpp`,
  registers 22h and 27h) and treats 1.5 s as its own long press. **VERIFY** on the
  board that the hold really takes 10 s ([checklist, Phase 0 "Keys"](hardware-test.md#keys)).
- **BOOT** (Key1): GPIO0, low = pressed, direct GPIO, can wake from any sleep.

## I2C bus devices (GPIO14 SCL / GPIO15 SDA)

| Device | Address | Source |
|--------|---------|--------|
| TCA9554 expander | 0x20 | [SCH], [BSP] |
| CST820 touch (V2) | 0x15 | [BSP] via `ESP_LCD_TOUCH_IO_I2C_CST816S_CONFIG` |
| FT3168 touch (V1) | 0x38 | [BSP] via `ESP_LCD_TOUCH_IO_I2C_FT5x06_CONFIG` |
| QMI8658 IMU | 0x6B | [SCH] "6/9-Axis" ("0X6B") |
| AXP2101 PMIC | 0x34 | chip default. **VERIFY** with i2c scan |
| PCF85063 RTC | 0x51 | chip default. **VERIFY** with i2c scan |
| ES8311 codec | 0x18 | chip default. **VERIFY** with i2c scan |

## Power

- The PCF85063 RTC is powered from `VCC-RTC` (AXP2101 RTCLDO), so it keeps time while the
  AXP2101 is "off", as long as the battery is connected. [SCH], [DOCS]
- The USB-C socket's VBUS goes straight to the AXP2101 `VBUS` pin (37), with no diode or
  switch between them. A TVS diode (TVS1, LTVS16H5.0ET5G) sits across VBUS and GND. CC1 and CC2
  each have a 5.1 kΩ pull-down, so the board charges from a C-to-C cable too. [SCH]
- **Pogo (dock) power** goes in at the factory header along the top edge of the board back,
  not at the USB-C socket. The header holes are the schematic's test points. Its right-hand
  end, seen from the back with USB-C on the left, reads `… RXD TXD GND 3V3 GND VBUS`. [SCH],
  board silkscreen (photo 2026-12-19)

  | Wire | Header pad | Schematic |
  |------|------------|-----------|
  | Pogo centre (+5 V) → SS14 anode, SS14 cathode → | **VBUS** (corner pad) | TP2 |
  | Pogo ring (GND) → | **GND** (next to VBUS) | TP3 |

  - The pad pitch is fine, about 1.27 mm (estimated from a photo). Use 28–30 AWG wire and a
    fine tip. After soldering, check with a meter that VBUS and GND are not bridged to 3V3 or
    TXD: 5 V on the 3V3 pad would damage the 3.3 V rail.
  - Don't let the wire come out of the far side of the hole, because the display sits under the board.
    Tin the wire, put it only partway into the hole (or lay it on the pad), and cut it flush.
  - The SS14 stops the pogo contacts going live when a USB cable is plugged into the puck, and
    blocks reverse polarity from a puck docked off-centre. It drops VBUS on the dock to about
    4.6 V, which is still within the AXP2101's input range. Sleeve it in heatshrink and keep it
    in the wire run near the pogo.
  - Where the wires go in the cover: [enclosure README](https://github.com/loidolt/kitchen-timer-pucks/blob/main/hardware/enclosure/README.md#what-it-holds).
- Battery: MX1.25 2-pin. [DOCS] The Waveshare wiki recommends a "3.85×24×28 400 mAh" cell,
  which is the same size the brief gives for a "~200 mAh" cell. **VERIFY** the capacity
  printed on the cell before choosing the charge current.
- Display power can be cut with EXIO1 (DSI_PWR_EN). The speaker amp can be cut with GPIO46.

## Drivers and libraries (Espressif component registry, checked 2026-11-27)

| Need | Component | Notes |
|------|-----------|-------|
| Board bring-up (display, touch, I2C, LVGL port) | `waveshare/esp32_s3_touch_amoled_1_8` 2.0.3 | Needs IDF ≥ 5.3. Waveshare examples target IDF 5.5 |
| CO5300 panel | `espressif/esp_lcd_co5300` 2.2.0 | pulled in by the BSP |
| CST820 touch | `espressif/esp_lcd_touch_cst816s` 1.1.2 | pulled in by the BSP |
| Expander | `espressif/esp_io_expander_tca9554` 2.0.3 | pulled in by the BSP |
| LVGL 9 + port | `lvgl/lvgl` 9.x, `espressif/esp_lvgl_port` 2.x | |
| AXP2101 | XPowersLib (C++), vendored by Waveshare's IDF example [PMU] | Vendored source in `firmware/components/XPowersLib` |
| QMI8658 | `waveshare/qmi8658` 2.0.2, or `lewisxhe/sensorlib` 0.4.1 | |
| PCF85063 | `waveshare/pcf85063a` 2.1.0, or SensorLib | |
| ES8311 | `espressif/esp_codec_dev` (the BSP pins ~1.5) | |
