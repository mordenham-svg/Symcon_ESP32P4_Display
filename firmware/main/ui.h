#pragma once
#include <stdbool.h>
#include "radar_ld2410.h"
#include <stdint.h>
#include "lvgl.h"
#include "cJSON.h"

/* Alle Funktionen nur mit gehaltenem anzeige_sperren() aufrufen. */

/* Startbildschirm "Warte auf Konfiguration" */
void ui_erstellen(void);

/* Baut die Seiten und Kacheln aus der JSON-Konfiguration von Symcon neu auf. */
void ui_konfig_uebernehmen(const char *json);

/* Neuer Wert einer Kachel (Text wie in Symcon formatiert, Zustand, Rohwert).
 * farbe (0xRRGGBB) und symbol (Font-Awesome-Name) aus einer Zustandsregel
 * ersetzen Kachelfarbe/Symbol bis zum naechsten Wert; -1 bzw. NULL/"" = aus config. */
void ui_wert_setzen(int id, const char *text, bool an, float wert, int32_t farbe, const char *symbol);

/* Pakete aus <topic>/trend/<id>, <topic>/energie/<id>, <topic>/kalender/<id>
 * (Formate siehe docs/schnittstelle-kacheln-2.md 4.3-4.5). Unbekannte IDs
 * und Kacheln anderen Typs werden ignoriert. */
void ui_trend_setzen(int id, const cJSON *paket);
void ui_energie_setzen(int id, const cJSON *paket);
void ui_kalender_setzen(int id, const cJSON *paket);
/* Paket aus <topic>/diagramm/<id> (balken/linie, docs/schnittstelle-kacheln-3.md 3.3) */
void ui_diagramm_setzen(int id, const cJSON *paket);
/* Spotify (docs/schnittstelle-kacheln-4.md 4): Zustand aus <topic>/spotify/<id>,
 * Geraete-/Favoritenliste aus <topic>/spotify/<id>/liste */
void ui_spotify_setzen(int id, const cJSON *paket);
void ui_spotify_liste_setzen(int id, const cJSON *liste);
/* Werte-Kachel: Paket {"w": [...]} aus <topic>/werte/<id> (docs/schnittstelle-kacheln-5.md 4);
 * wird auch ohne passende Kachel gemerkt (Neuaufbau, Paket vor config) */
void ui_werte_setzen(int id, const cJSON *paket);
/* Wetter-Kachel: Paket aus <topic>/wetter/<id> (docs/schnittstelle-kacheln-6.md 2);
 * wird wie bei werte auch ohne passende Kachel gemerkt */
void ui_wetter_setzen(int id, const cJSON *paket);
/* Heizungs-Kachel: Paket {"soll", "st", "it"} aus <topic>/heizung/<id>
 * (docs/schnittstelle-kacheln-7.md 3.3); wird wie bei werte auch ohne passende Kachel gemerkt */
void ui_heizung_setzen(int id, const cJSON *paket);

/* Kopfzeile: WLAN-Symbol (Farbe je nach Verbindung), Uhrzeit und Datum, 2x pro Sekunde */
void ui_status_anzeigen(bool wlan, bool mqtt, const radar_daten_t *r, bool anwesend);

/* Sperre: im Ruhezustand weckt die erste Beruehrung nur das Display,
 * ohne eine Kachel auszuloesen. */
void ui_sperre(bool aktiv);
/* false, solange die Ruhe-Sperre aktiv ist (Display schlaeft); nur im Display-Lock */
bool ui_wach(void);

/* Bildschirm mit den Seiten (fuer die Rueckkehr aus der Einrichtung) */
lv_obj_t *ui_hauptbildschirm(void);

/* Kopfzeile: Temperatur und freier Text aus <topic>/kopf ("" = ausblenden);
 * gezeigt nur, wenn config "kopf" das Feld einschaltet */
void ui_kopf_setzen(const char *temp, const char *text);

/* Meldung mittig ueber allem (z. B. Firmware-Update), NULL = ausblenden */
void ui_meldung(const char *text);
