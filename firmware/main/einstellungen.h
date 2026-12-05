#pragma once
#include "sdkconfig.h"

/* Laufzeit-Einstellungen: Startwerte aus menuconfig, werden von der
 * Symcon-Konfiguration ("anzeige") überschrieben. */
typedef struct {
    volatile int timeout_s;
    volatile int hell_an;
    volatile int hell_ruhe;
    volatile int radar_cm;
} einstellungen_t;

extern einstellungen_t g_einst;
