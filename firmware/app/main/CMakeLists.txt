idf_component_register(
    SRCS app_main.c hal_esp32.c net_time.c radio.c peers.c
    REQUIRES board core ui nvs_flash esp_timer esp_wifi esp_netif esp_event esp_pm lwip
)
