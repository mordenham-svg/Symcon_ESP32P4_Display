/*
 * ui_diagramm.h – Diagramm-Kacheln (Typ "balken" = Balkendiagramm, Typ "linie" = Liniendiagramm)
 *
 * Schnittstelle laut docs/schnittstelle-kacheln-3.md Abschnitt 3 und 6.
 * Alle Funktionen werden im LVGL-Kontext aufgerufen (Display-Lock gehalten).
 */
#pragma once

#include "lvgl.h"
#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Erzeugt den Diagramm-Inhalt in 'kachel' (Container, Größe schon gesetzt).
   kachel_cfg: cJSON der Kachel aus config (liest "text" als Titel und "diagramm":
   {"art":"balken"|"linie","gestapelt":bool,"legende":bool,"reihen":[{"n":"..","f":<rgb>}]}).
   Rückgabe: Zeiger für spätere Updates (NULL bei Fehler). */
void *ui_diagramm_erzeugen(lv_obj_t *kachel, const cJSON *kachel_cfg);

/* Neues Paket aus <topic>/diagramm/<id> (Format siehe Abschnitt 3.3). */
void ui_diagramm_paket(void *h, const cJSON *paket);

/* Kachel wird zerstört (Seitenwechsel/Neuaufbau). Darf vor oder nach dem Löschen der Kachel aufgerufen werden. */
void ui_diagramm_freigeben(void *h);

#ifdef __cplusplus
}
#endif
