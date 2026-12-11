idf_component_register(
    SRCS
        board.c
        board_pmic.cpp
        board_imu.c
        board_rtc.c
        board_audio.c
        board_input.c
    INCLUDE_DIRS include
    REQUIRES esp32_s3_touch_amoled_1_8 esp_driver_i2c esp_driver_gpio esp_timer core
    PRIV_REQUIRES XPowersLib esp_lcd espressif__esp_lcd_touch nvs_flash
)
