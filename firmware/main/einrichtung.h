#pragma once
#include <stdbool.h>

/*
 * Einrichtungsseite auf dem Display: WLAN (mit Netzsuche) und MQTT-Server.
 * Erscheint beim ersten Start automatisch; spaeter ueber die Kopfzeile
 * (3 s gedrueckt halten) oder den Knopf auf dem Wartebildschirm.
 * Speichern schreibt ins NVS und startet das Display neu.
 *
 * Nur mit gehaltenem bsp_display_lock() aufrufen; WLAN muss gestartet sein.
 */
void einrichtung_oeffnen(bool abbrechen_moeglich);
