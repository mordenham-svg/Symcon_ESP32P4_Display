/*
 * ui_spotify.h – Kachel „spotify“ (docs/schnittstelle-kacheln-4.md, Abschnitt 8)
 *
 * Zeigt Titel/Interpret/Cover/Fortschritt aus <topic>/spotify/<id>, Tasten
 * ⏮ ⏯ ⏭ in der Kachel; Antippen öffnet ein Vollbild auf lv_layer_top() mit
 * Zufall, Wiederholen, „Gefällt mir“, Lautstärke, Gerät und Favoriten.
 * Befehle gehen als Text über aktion/<id> (Abschnitt 5).
 *
 * Alle Funktionen im LVGL-Kontext (unter Display-Lock) aufrufen.
 */
#pragma once

#include "lvgl.h"
#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Legt den Inhalt in „kachel“ an (Größe muss bekannt sein); liest
 * kachel_cfg->id, ->h und ->spotify {"cover": "/hook/…", "port": 3777}.
 * Rückgabe: Handle, NULL bei Speicherfehler. */
void *ui_spotify_erzeugen(lv_obj_t *kachel, const cJSON *kachel_cfg);

/* Zustandspaket aus <topic>/spotify/<id> (Abschnitt 4) */
void  ui_spotify_paket(void *h, const cJSON *paket);

/* Listen aus <topic>/spotify/<id>/liste {"dev":[…],"fav":[…]} */
void  ui_spotify_liste(void *h, const cJSON *liste);

/* Gibt alles frei (Timer, Vollbild, Cover-Puffer). Darf auch nach dem
 * Löschen der Kachel durch LVGL aufgerufen werden. NULL ist erlaubt. */
void  ui_spotify_freigeben(void *h);

#ifdef __cplusplus
}
#endif
