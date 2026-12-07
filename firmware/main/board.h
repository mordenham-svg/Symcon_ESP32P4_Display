#pragma once
/*
 * Board-Abstraktion: alles, was sich zwischen den unterstützten Displays
 * unterscheidet. Das Board wird beim Bauen gewählt (idf.py -DBOARD=lcd5|lcd4b),
 * die Kennwerte kommen aus boards/<board>/wd_board/Kconfig.
 *
 * Die Bildschirmgröße steht hier nur zur Information – die Oberfläche liest
 * sie zur Laufzeit aus LVGL (lv_display_get_horizontal/vertical_resolution).
 */
#include "sdkconfig.h"

#if CONFIG_WD_BOARD_LCD5
#define BOARD_NAME          "Waveshare ESP32-P4-WIFI6-Touch-LCD-5"
#define BOARD_BREITE        720
#define BOARD_HOEHE         1280
#define BOARD_BL_EN_GPIO    (-1)      /* Beleuchtung nur über das Board-Paket (PWM) */
#elif CONFIG_WD_BOARD_LCD4B
#define BOARD_NAME          "Waveshare ESP32-P4-WIFI6-Touch-LCD-4B"
#define BOARD_BREITE        720
#define BOARD_HOEHE         720
#define BOARD_BL_EN_GPIO    33        /* Freigabe der Hintergrundbeleuchtung (PWM: GPIO26 im Board-Paket) */
#else
#error "Kein Board gewählt (boards/<board>/wd_board fehlt im Build)"
#endif

/* Kurzname, wird u. a. in der hallo-Nachricht an Symcon gemeldet ("lcd5", "lcd4b") */
#define BOARD_MODELL        CONFIG_WD_BOARD_MODELL

/* Standard-Pins des Radars HLK-LD2410C (überschreibbar in menuconfig) */
#define BOARD_RADAR_RX_STD  CONFIG_WD_BOARD_RADAR_RX_STD
#define BOARD_RADAR_TX_STD  CONFIG_WD_BOARD_RADAR_TX_STD
#define BOARD_RADAR_OUT_STD CONFIG_WD_BOARD_RADAR_OUT_STD

/* Projektname der Firmware je Board (OTA-Prüfung, Dateiname der .bin) */
#define BOARD_PROJEKT_LCD5  "wanddisplay"
#define BOARD_PROJEKT_LCD4B "wanddisplay-4b"
