#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* Zielzustand laut LD2410-Protokoll */
typedef enum {
    RADAR_KEIN_ZIEL   = 0,
    RADAR_BEWEGT      = 1,
    RADAR_STATISCH    = 2,
    RADAR_BEIDES      = 3,
} radar_zustand_t;

typedef struct {
    bool     daten_ok;          /* in der letzten Sekunde ein gueltiges UART-Paket */
    bool     out_pin;           /* Pegel am OUT-Pin (falls angeschlossen) */
    radar_zustand_t zustand;
    uint16_t abstand_bewegt_cm;
    uint8_t  energie_bewegt;
    uint16_t abstand_statisch_cm;
    uint8_t  energie_statisch;
    uint16_t abstand_cm;        /* "Detection distance" des Radars */
} radar_daten_t;

/* Startet UART + Lese-Task. */
esp_err_t radar_start(void);

/* Liefert den aktuellen Stand (threadsicher). */
void radar_lesen(radar_daten_t *out);
