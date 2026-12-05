#pragma once
#include <stdbool.h>
#include <time.h>

/*
 * Uhrzeit: per SNTP (Zeitserver aus menuconfig, Standard pool.ntp.org).
 * Ohne Internet setzt das Symcon-Modul die Zeit (Feld "zeit" in <topic>/kopf).
 * Zeitzone aus menuconfig (Standard Mitteleuropa mit Sommerzeit).
 */
void zeit_start(void);              /* nach esp_netif_init() aufrufen */
bool zeit_gueltig(void);
void zeit_von_symcon(time_t unix);  /* nur genutzt, solange SNTP nicht synchronisiert hat */
