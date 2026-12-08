/*
 * ui_energie.h – Energie-Kachel (Typ "energie" = Energiefluss)
 *
 * Schnittstelle laut docs/schnittstelle-kacheln-2.md Abschnitt 7 und -3.md Abschnitt 2.
 * Balken-/Liniendiagramme ("balken"/"linie"): ui_diagramm.h.
 * Alle Funktionen werden im LVGL-Kontext aufgerufen (Display-Lock gehalten).
 */
#pragma once

#include "lvgl.h"
#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Erzeugt den Inhalt einer Energie-Kachel in 'kachel' (Container, Größe schon gesetzt). typ: "energie" (andere Typen -> NULL).
   cfg: cJSON der Kachel aus config (Feld energie; Kreise nur fuer energie.rollen). Rückgabe: Zeiger für spätere Updates. */
void *ui_energie_erzeugen(lv_obj_t *kachel, const char *typ, const cJSON *cfg);

/* Neues Paket aus <topic>/energie/<id> (JSON-Text, schon UTF-8). Aufruf im LVGL-Kontext (Display-Lock gehalten). */
void ui_energie_paket(void *h, const cJSON *paket);

/* Kachel wird zerstört (Seitenwechsel/Neuaufbau). */
void ui_energie_freigeben(void *h);

/* Punkte anhalten (true), z. B. waehrend zwischen Seiten gewischt wird */
void ui_energie_pause(bool pause);

#ifdef __cplusplus
}
#endif
