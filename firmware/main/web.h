#pragma once
#include <stdbool.h>

/*
 * Webseite auf dem Display (http://<IP>/): Version anzeigen und Firmware
 * aktualisieren (OTA). Geschützt mit HTTP-Basic-Auth, Benutzer "admin",
 * Passwort aus der Einrichtung (leer = ohne Passwort).
 *
 * Nach einem Update startet die neue Firmware "auf Probe": erst wenn sie
 * wieder im WLAN ist, wird sie als gültig markiert. Startet sie vorher neu,
 * kehrt der Bootloader zur vorherigen Version zurück.
 */
void web_start(void);          /* beim ersten Erhalt einer IP aufrufen */
void web_ota_pruefen(void);    /* beim Start aufrufen: Rückfall-Überwachung */
void web_ota_bestaetigen(void);/* WLAN steht -> neue Firmware ist gültig */
