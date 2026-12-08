/*
 * ui_kamera.h – Kachel „kamera“ (Schnittstelle Kacheln 3, Abschnitt 5.4)
 *
 * Holt in einer Hintergrund-Task per HTTP ein JPEG vom Symcon-WebHook
 * (Host = MQTT-Server aus den Einstellungen, Port/Pfad aus kachel_cfg->kamera),
 * dekodiert es mit dem Hardware-JPEG-Decoder nach RGB565 und zeigt es in der
 * Kachel an. Antippen öffnet ein Vollbild-Overlay auf lv_layer_top().
 *
 * Beide Funktionen müssen im LVGL-Kontext (unter Display-Lock) aufgerufen werden.
 */
#pragma once

#include "lvgl.h"
#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Legt den Bildinhalt in „kachel“ an; liest kachel_cfg->kamera
 * {"pfad": "...", "port": 3777, "intervall": 10, "voll": 2}.
 * Rückgabe: Handle (nie NULL bei Erfolg), NULL bei Speicherfehler. */
void *ui_kamera_erzeugen(lv_obj_t *kachel, const cJSON *kachel_cfg);

/* Gibt alles frei (Timer, Puffer, offene Aufträge). Darf auch aufgerufen
 * werden, wenn LVGL die Kachel bereits gelöscht hat. NULL ist erlaubt. */
void  ui_kamera_freigeben(void *h);

#ifdef __cplusplus
}
#endif
