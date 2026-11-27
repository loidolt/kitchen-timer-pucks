# Vendored third-party components

## esp32_s3_touch_amoled_1_8 (Waveshare BSP)

- Source: Espressif registry `waveshare/esp32_s3_touch_amoled_1_8` **v2.0.3**
  (upstream `waveshareteam/Waveshare-ESP32-components`, commit `9f4030c`, path `bsp/esp32_s3_touch_amoled_1_8`).
- License: Apache-2.0 (`LICENSE` in the folder).
- Why vendored: the registry version keeps the panel, panel IO and touch handles private,
  so the app cannot put the AMOLED to sleep. The directory name matches the registry
  component name, so this local copy takes precedence.
- Local patch (search for `kitchen-timer-pucks patch`):
  - `bsp_display_get_panel()`, `bsp_display_get_panel_io()`, `bsp_display_get_touch()`
    accessors in `include/bsp/esp32_s3_touch_amoled_1_8.h` and `esp32_s3_touch_amoled_1_8.c`.
  - `bsp_audio_channels_disable()`: `bsp_audio_init()` leaves both I2S channels enabled,
    which holds a power-management lock and blocks light sleep. We disable them after
    init; `esp_codec_dev` then enables TX only while a chime plays.
- Note: the BSP does not drive the TCA9554 at all. LCD reset (EXIO0), display power
  (EXIO1) and touch reset (EXIO2) float high on the expander's power-on pull-ups. Our
  `board` component drives them explicitly.

## XPowersLib (AXP2101 driver)

- Source: copy shipped in `waveshareteam/ESP32-S3-Touch-AMOLED-1.8`,
  `examples/esp-idf/90_axp2101_pmu/components/XPowersLib` at commit `01fd320`
  (2026-11-18). Upstream: `github.com/lewisxhe/XPowersLib`.
- License: MIT (per file headers, author Lewis He).
- Why vendored: not on the Espressif registry. This copy is the one Waveshare builds
  under ESP-IDF 5.5 for this exact board.
- No local changes.
- Known defects in this copy, worked around in `board/board_pmic.cpp` (which writes the
  charge registers itself and reads them back):
  - `setChargerTerminationCurr()` reads REG 63H and writes the result to REG 62H, the
    constant-current register. Called after `setChargerConstantCurr()`, it replaces the
    charge current. **Do not call it.**
  - `setPrechargeCurr()` masks two bits of a four-bit field, `setChargeTargetVoltage()` two
    bits of a three-bit field: old high bits survive, and the getters hide them.

**Do not flash Waveshare's `90_axp2101_pmu` example onto a puck.** It sets 400 mA charge
current, which is 2C for the 200 mAh cell.
