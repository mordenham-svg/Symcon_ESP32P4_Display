#pragma once
#include <stdbool.h>
#include "sdkconfig.h"

/* Laufzeit-Einstellungen: Startwerte aus menuconfig, werden von der
 * Symcon-Konfiguration ("anzeige") überschrieben. */
typedef struct {
    volatile int timeout_s;
    volatile int hell_an;
    volatile int hell_ruhe;
    volatile int radar_cm;
    /* Ausrichtung, mit der die Anzeige gestartet wurde (true = quer, um 90°
     * gedreht). Kommt beim Start aus dem NVS; ändert Symcon sie, wird
     * gespeichert und neu gestartet (der Adapter dreht nur ab dem Start). */
    bool quer;
} einstellungen_t;

extern einstellungen_t g_einst;
