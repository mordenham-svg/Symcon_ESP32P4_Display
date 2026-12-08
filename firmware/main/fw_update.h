#pragma once
#include <stdbool.h>

/*
 * Firmware-Update per MQTT-Auftrag (docs/schnittstelle-firmware-update.md 2 und 6).
 *
 * Symcon schickt <topic>/update mit Pfad, Port, Version, Größe und SHA-256;
 * das Display lädt die .bin selbst über den WebHook des Moduls
 * (http://<MQTT-Server>:<port><pfad>), prüft sie, schreibt sie in die freie
 * OTA-Partition und startet neu. Fortschritt geht nach <topic>/update/status
 * und als Meldung auf das Display. Rückfallschutz wie bei der Webseite.
 */

/* Gemeinsame Sperre für Webseiten- und MQTT-Update (atomar).
 * update_belegen() liefert false, wenn schon ein Update läuft. Nach einem
 * erfolgreichen Update wird nicht freigegeben (Neustart folgt). */
bool update_belegen(void);
void update_freigeben(void);

/* Nutzlast von <topic>/update (JSON) aus dem MQTT-Empfang; prüft den Auftrag
 * und startet bei Bedarf die Update-Task. Kehrt sofort zurück. */
void fw_update_auftrag(const char *json);
