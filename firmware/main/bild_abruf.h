/*
 * bild_abruf.h – gemeinsamer Bild-Abruf für Kamera- und Spotify-Kachel
 * (docs/schnittstelle-kacheln-3.md 5.4, docs/schnittstelle-kacheln-4.md 8)
 *
 * Eine Hintergrund-Task arbeitet Aufträge {URL, b, h, Rückruf} nacheinander ab
 * (immer nur ein Abruf gleichzeitig): HTTP-GET <basis>&b=<b>&h=<h> (b/h auf
 * Vielfache von 16 gerundet), JPEG per Hardware-Decoder nach RGB565 in einen
 * PSRAM-Puffer, dann unter Display-Lock der Rückruf.
 *
 * Ein „Ziel“ besitzt zwei Bildpuffer (Doppelpuffer): der angezeigte bleibt
 * unangetastet, dekodiert wird in den anderen.
 *
 * Alle Funktionen nur unter Display-Lock (LVGL-Kontext) aufrufen.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct bild_ziel bild_ziel_t;

/* Ergebnis eines Auftrags, im Abruf-Task unter Display-Lock aufgerufen.
 * bild == NULL: Abruf/Dekodierung fehlgeschlagen.
 * bild bleibt gültig bis zum nächsten erfolgreichen Rückruf desselben Ziels,
 * bis bild_ziel_leeren() oder bild_ziel_freigeben(); der Bild-Cache für bild
 * ist bereits verworfen (direkt an lv_image_set_src übergeben). */
typedef void (*bild_fertig_t)(void *nutzer, const lv_image_dsc_t *bild);

/* Neues Ziel; NULL bei Speichermangel. Startet bei Bedarf die Task. */
bild_ziel_t *bild_ziel_neu(bild_fertig_t fertig, void *nutzer);

/* Auftrag einstellen. basis = vollständige URL ohne b/h.
 * false, wenn für das Ziel schon ein Auftrag offen ist oder die
 * Warteschlange voll ist. */
bool bild_auftrag(bild_ziel_t *z, const char *basis, int b, int h);

/* true, solange ein Auftrag des Ziels wartet oder läuft */
bool bild_ziel_beschaeftigt(const bild_ziel_t *z);

/* Ergebnisse offener Aufträge verwerfen (Rückruf kommt für sie nicht mehr). */
void bild_ziel_verwerfen(bild_ziel_t *z);

/* Wie verwerfen, zusätzlich Bildpuffer freigeben, sofern gerade kein Auftrag
 * läuft. Vorher das Bild aus allen lv_image-Objekten entfernen! */
void bild_ziel_leeren(bild_ziel_t *z);

/* Ziel freigeben; läuft gerade ein Auftrag, gibt die Task es danach frei.
 * Der Rückruf wird danach nie mehr aufgerufen. NULL ist erlaubt. */
void bild_ziel_freigeben(bild_ziel_t *z);

/* "http://<MQTT-Server>:<port><pfad>"; false, wenn Pfad/Server fehlt oder
 * die URL nicht in out passt. */
bool bild_basis_url(char *out, size_t n, int port, const char *pfad);

#ifdef __cplusplus
}
#endif
