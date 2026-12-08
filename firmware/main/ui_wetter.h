/*
 * ui_wetter.h – Wetter-Kachel (Typ "wetter": "jetzt" + Tagesvorhersage)
 *
 * Schnittstelle laut docs/schnittstelle-kacheln-6.md Abschnitt 2 und 4.
 * Alle Funktionen werden im LVGL-Kontext aufgerufen (Display-Lock gehalten).
 */
#pragma once

#include "lvgl.h"
#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Erzeugt den Inhalt in 'kachel' (Container, Groesse schon bekannt).
   kachel_cfg: cJSON der Kachel aus config (liest "text" als Ueberschrift, "b"/"h"
   fuer die Anordnung und "wetter": {"tage": 0..7}).
   Rueckgabe: Zeiger fuer spaetere Pakete (NULL bei Fehler). */
void *ui_wetter_erzeugen(lv_obj_t *kachel, const cJSON *kachel_cfg);

/* Paket aus <topic>/wetter/<id> (Format Abschnitt 2); "jetzt" darf null sein,
   "tage" leer. NULL = kein Paket (Symbol "cloud", "–"). */
void ui_wetter_paket(void *h, const cJSON *paket);

/* Kachel wird zerstoert (Neuaufbau). Darf vor oder nach dem Loeschen der Kachel aufgerufen werden. */
void ui_wetter_freigeben(void *h);

#ifdef __cplusplus
}
#endif
