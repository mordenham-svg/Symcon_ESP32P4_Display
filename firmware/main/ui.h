#pragma once
#include <stdbool.h>
#include "radar_ld2410.h"

/* Alle Funktionen nur mit gehaltenem bsp_display_lock() aufrufen. */
void ui_erstellen(void);
void ui_radar_anzeigen(const radar_daten_t *r, bool anwesend);
void ui_licht_setzen(int kanal, bool an);

/* Sperre: im Ruhezustand weckt die erste Beruehrung nur das Display,
 * ohne einen Taster auszuloesen. */
void ui_sperre(bool aktiv);
