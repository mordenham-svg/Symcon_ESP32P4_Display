#pragma once
#include <stdbool.h>

/* WLAN über den ESP32-C6 (esp_hosted / esp_wifi_remote) */

/* Startet WLAN im Station-Modus. Leere SSID: nur starten (fuer die Suche),
 * keine Verbindung aufbauen. */
void wlan_start(const char *ssid, const char *pass);
bool wlan_verbunden(void);

/* Sucht Netze im Hintergrund. Das Ergebnis (SSIDs nach Empfang sortiert,
 * durch '\n' getrennt, ohne Doppelte) kommt im Rueckruf aus einer eigenen
 * Task, also OHNE bsp_display_lock. Der Text gehoert dem Aufrufer nicht. */
typedef void (*wlan_suche_cb_t)(const char *liste, int anzahl);
void wlan_suchen(wlan_suche_cb_t cb);
