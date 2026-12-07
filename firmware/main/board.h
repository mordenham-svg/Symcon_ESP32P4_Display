#pragma once
/*
 * Board-Abstraktion: alles, was sich zwischen den unterstützten Displays
 * unterscheidet. Das Board wird beim Bauen gewählt
 * (idf.py -DBOARD=lcd5|lcd4b|lcd7|lcd8|lcd10),
 * die Kennwerte kommen aus boards/<board>/wd_board/Kconfig.
 *
 * Die Bildschirmgröße steht hier nur zur Information – die Oberfläche liest
 * sie zur Laufzeit aus LVGL (lv_display_get_horizontal/vertical_resolution).
 */
#include <string.h>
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
/*
 * LCD-X-Familie: ein Board-Paket (waveshare/esp32_p4_wifi6_touch_lcd_x), Panel
 * per CONFIG_BSP_LCD_TYPE_* in sdkconfig.defaults.<board>. Beleuchtung per PWM
 * auf GPIO26 im Board-Paket, keine eigene Freigabe-Leitung nötig.
 */
#elif CONFIG_WD_BOARD_LCD7
#define BOARD_NAME          "Waveshare ESP32-P4-WIFI6-Touch-LCD-7"
#define BOARD_BREITE        720
#define BOARD_HOEHE         1280
#define BOARD_BL_EN_GPIO    (-1)
#elif CONFIG_WD_BOARD_LCD8
#define BOARD_NAME          "Waveshare ESP32-P4-WIFI6-Touch-LCD-8"
#define BOARD_BREITE        800
#define BOARD_HOEHE         1280
#define BOARD_BL_EN_GPIO    (-1)
#elif CONFIG_WD_BOARD_LCD10
#define BOARD_NAME          "Waveshare ESP32-P4-WIFI6-Touch-LCD-10.1"
#define BOARD_BREITE        800
#define BOARD_HOEHE         1280
#define BOARD_BL_EN_GPIO    (-1)
#else
#error "Kein Board gewählt (boards/<board>/wd_board fehlt im Build)"
#endif

/* Kurzname, wird u. a. in der hallo-Nachricht an Symcon gemeldet ("lcd5", "lcd4b", "lcd7", ...) */
#define BOARD_MODELL        CONFIG_WD_BOARD_MODELL

/* Standard-Pins des Radars HLK-LD2410C (überschreibbar in menuconfig) */
#define BOARD_RADAR_RX_STD  CONFIG_WD_BOARD_RADAR_RX_STD
#define BOARD_RADAR_TX_STD  CONFIG_WD_BOARD_RADAR_TX_STD
#define BOARD_RADAR_OUT_STD CONFIG_WD_BOARD_RADAR_OUT_STD

/* Projektname der Firmware je Board (OTA-Prüfung, Dateiname der .bin);
 * muss zu WD_PROJEKT_<board> in firmware/CMakeLists.txt passen */
#define BOARD_PROJEKT_LCD5  "wanddisplay"
#define BOARD_PROJEKT_LCD4B "wanddisplay-4b"
#define BOARD_PROJEKT_LCD7  "wanddisplay-7"
#define BOARD_PROJEKT_LCD8  "wanddisplay-8"
#define BOARD_PROJEKT_LCD10 "wanddisplay-10"

/* Ergebnisdatei des eigenen Boards (Hinweis auf der Update-Webseite) */
#if CONFIG_WD_BOARD_LCD5
#define BOARD_BIN_DATEI     "build/" BOARD_PROJEKT_LCD5 ".bin"
#elif CONFIG_WD_BOARD_LCD4B
#define BOARD_BIN_DATEI     "build_lcd4b/" BOARD_PROJEKT_LCD4B ".bin"
#elif CONFIG_WD_BOARD_LCD7
#define BOARD_BIN_DATEI     "build_lcd7/" BOARD_PROJEKT_LCD7 ".bin"
#elif CONFIG_WD_BOARD_LCD8
#define BOARD_BIN_DATEI     "build_lcd8/" BOARD_PROJEKT_LCD8 ".bin"
#elif CONFIG_WD_BOARD_LCD10
#define BOARD_BIN_DATEI     "build_lcd10/" BOARD_PROJEKT_LCD10 ".bin"
#endif

/*
 * Zu einem fremden Projektnamen (aus dem Kopf einer hochgeladenen .bin) das
 * passende Display als Text, z. B. "das 7-Zoll-Display (LCD-7)".
 * NULL = keine Wanddisplay-Firmware.
 */
static inline const char *board_projekt_display(const char *projekt)
{
    static const struct {
        const char *projekt;
        const char *display;
    } tabelle[] = {
        {BOARD_PROJEKT_LCD5, "das 5-Zoll-Display (LCD-5)"},
        {BOARD_PROJEKT_LCD4B, "das 4-Zoll-Display (LCD-4B)"},
        {BOARD_PROJEKT_LCD7, "das 7-Zoll-Display (LCD-7)"},
        {BOARD_PROJEKT_LCD8, "das 8-Zoll-Display (LCD-8)"},
        {BOARD_PROJEKT_LCD10, "das 10,1-Zoll-Display (LCD-10.1)"},
    };
    for (size_t i = 0; i < sizeof(tabelle) / sizeof(tabelle[0]); i++) {
        if (strcmp(projekt, tabelle[i].projekt) == 0) {
            return tabelle[i].display;
        }
    }
    return NULL;
}
