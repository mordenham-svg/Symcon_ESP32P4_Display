/*
 * ui_heizung.h – Kachel „heizung“ (docs/schnittstelle-kacheln-7.md, Abschnitt 3)
 *
 * Soll/Ist aus <topic>/heizung/<id>, Drehregler (lv_arc, 270°). Große
 * Kacheln (≥ 2×2 bzw. kürzere Seite ≥ 260 px) sind direkt bedienbar, kleinere
 * öffnen beim Tippen eine Vollbild-Karte mit großem Regler, −/+ und „Fertig“.
 * Gesendet wird über aktion/<id> als „soll:21.5“.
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
 * kachel_cfg->id, ->b, ->h, ->text, ->farbe_an und ->heizung
 * {"min", "max", "schritt", "steuerbar", "ist"}. titel_px = Schriftgröße
 * des Kacheltexts. Rückgabe: Handle, NULL bei Speicherfehler. */
void *ui_heizung_erzeugen(lv_obj_t *kachel, const cJSON *kachel_cfg, int titel_px);

/* Paket aus <topic>/heizung/<id> {"soll": 21.5, "st": "21,5 °C", "it": "20,8 °C"};
 * NULL = noch keins */
void  ui_heizung_paket(void *h, const cJSON *paket);

/* Gibt alles frei (Timer, evtl. offene Vollbild-Karte). NULL ist erlaubt. */
void  ui_heizung_freigeben(void *h);

/* Schließt eine offene Vollbild-Karte (z. B. beim Einschlafen des Displays) */
void  ui_heizung_vollbild_schliessen(void);

#ifdef __cplusplus
}
#endif
