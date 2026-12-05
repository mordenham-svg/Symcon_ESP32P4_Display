#pragma once
#include <stdbool.h>

/*
 * Schnittstelle zu dem, was geschaltet wird (Shelly, Home Assistant, Relais ...).
 * Aktuell nur ein Platzhalter, der ins Log schreibt.
 */
#define STEUERUNG_KANAELE 2

void steuerung_init(void);

/* Wird von der Oberflaeche aufgerufen, wenn ein Taster betaetigt wurde. */
void steuerung_schalten(int kanal, bool an);
