idf_component_register(
    SRCS "main.c" "radar_ld2410.c" "steuerung.c" "ui.c"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_uart esp_driver_gpio esp_timer nvs_flash)
