idf_component_register(
    SRCS "main.c" "radar_ld2410.c" "ui.c" "ui_energie.c" "ui_diagramm.c" "ui_kamera.c" "ui_spotify.c" "ui_wetter.c" "ui_heizung.c" "bild_abruf.c"
         "wlan.c" "mqtt_anbindung.c" "schrift.c" "zugang.c" "einrichtung.c" "zeit.c" "web.c" "fw_update.c"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_uart esp_driver_gpio esp_timer nvs_flash
             esp_wifi esp_netif esp_event mqtt json
             esp_http_server esp_http_client esp_driver_jpeg
             app_update mbedtls esp_app_format
             wd_board
    EMBED_FILES "schriften/Montserrat-Medium.ttf" "schriften/fa-solid-900.ttf")
