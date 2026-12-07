#pragma once
#include <stdbool.h>

/*
 * Zugangsdaten fuer WLAN und MQTT, gespeichert im NVS (Namensraum "zugang").
 * Beim ersten Start ist nichts gespeichert: dann wird die Einrichtungsseite
 * gezeigt, vorbelegt mit den Werten aus menuconfig.
 */
typedef struct {
    char ssid[33];
    char wlan_pass[65];
    char server[64];      /* IP oder Hostname des Symcon-MQTT-Servers */
    int  port;
    char mqtt_user[64];
    char mqtt_pass[64];
    char topic[64];
    char web_pass[33];    /* Passwort der Update-Webseite (Benutzer "admin"), "" = ohne */
} zugang_t;

extern zugang_t g_zugang;

/* Laedt g_zugang. Liefert false, wenn noch nichts gespeichert ist
 * (g_zugang enthaelt dann die Vorbelegung aus menuconfig). */
bool zugang_laden(void);

/* Speichert z dauerhaft. */
bool zugang_speichern(const zugang_t *z);

/* Baut "mqtt://server:port". */
void zugang_mqtt_uri(char *out, int n);

/*
 * Ausrichtung der Anzeige (NVS-Namensraum "anzeige", Schluessel "quer").
 * Wird von der Symcon-Konfiguration ("ausrichtung") gesetzt und beim Start
 * gelesen, damit die Anzeige sofort richtig gedreht ist.
 */
/* Liefert die gespeicherte Ausrichtung (true = quer), sonst standard. */
bool ausrichtung_laden(bool standard);

/* Speichert die Ausrichtung dauerhaft; false bei Fehler. */
bool ausrichtung_speichern(bool quer);
