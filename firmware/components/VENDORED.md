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
    initialization. The speaker handle is duplex, so the codec can enable both TX and RX during playback.
  - Register the CO5300 through the generic SPI/QSPI display port so the draw buffer is released at transfer completion.
  - Allocate the LVGL draw buffer in internal DMA-capable RAM (`buff_dma = true`). In PSRAM, every flush needed an internal bounce buffer as large as the draw buffer, which failed once Wi-Fi was running and hung LVGL. Buffer height is `CONFIG_BSP_DISPLAY_LVGL_BUF_HEIGHT` (40 in `sdkconfig.common`).
  - Keep the touch interrupt registration and use a read callback that cancels a failed sample without aborting the timer.
  - Map the CST820's coordinates onto the panel in that read callback (`touch_map`): the response, measured on hardware, is about 1.25x the panel scale across the middle and compresses near the edges, so the mapping is piecewise-linear through measured knots. `bsp_touch_log_raw` logs the unmapped coordinates (bring-up Touch page).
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
- Local changes in `XPowersCommon.tpp` and `XPowersAXP2101.tpp` propagate a failed single-byte callback read as an error and read all three target-voltage bits. The chip probe leaves the TS ADC untouched until the board verifies charger disable.
- Known defects in this copy, worked around in `board/board_pmic.cpp` (which writes the
  charge registers itself and reads them back):
  - `setChargerTerminationCurr()` reads REG 63H and writes the result to REG 62H, the
    constant-current register. Called after `setChargerConstantCurr()`, it replaces the
    charge current. **Do not call it.**
  - `setPrechargeCurr()` masks two bits of a four-bit field, `setChargeTargetVoltage()` two
    bits of a three-bit field. Old high bits can survive those setters.

**Do not flash Waveshare's `90_axp2101_pmu` example onto a puck.** It sets 400 mA charge
current, which is 2C for the 200 mAh cell.
