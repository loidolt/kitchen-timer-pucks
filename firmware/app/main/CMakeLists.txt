idf_component_register(
    SRCS app_main.c hal_esp32.c
    REQUIRES board core ui nvs_flash esp_timer
)
