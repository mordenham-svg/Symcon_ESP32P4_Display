#pragma once
#include <stdbool.h>
#include "lvgl.h"

/*
 * Schriften zur Laufzeit aus eingebetteten TTF-Dateien (LVGL tiny_ttf):
 *  - Montserrat Medium (mit Umlauten, °, €)
 *  - Font Awesome 6 Free Solid (Symbole)
 * Jede Groesse wird beim ersten Gebrauch erzeugt und danach wiederverwendet.
 * Nur mit gehaltenem bsp_display_lock() aufrufen.
 */
const lv_font_t *schrift_text(int pixel);
const lv_font_t *schrift_symbol(int pixel);

/* Symbolname aus Symcon (Font-Awesome-Name oder klassischer Symcon-Name) in
 * UTF-8 umwandeln. Liefert false, wenn das Symbol unbekannt ist. */
bool schrift_symbol_utf8(const char *name, char out[5]);
