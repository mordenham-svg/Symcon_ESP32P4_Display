#pragma once
#include <stdbool.h>

/* MQTT-Verbindung zu IP-Symcon (Topics siehe Wanddisplay/module.php) */
void mqtt_start(void);
bool mqtt_verbunden(void);

/* Display -> Symcon */
void mqtt_aktion(int kachel_id, const char *wert);
void mqtt_anwesenheit(bool da);
/* <topic>/update/status (QoS 0, nicht retained): zustand "start" | "laedt" |
 * "fertig" | "fehler", prozent 0-100, kurzer deutscher Text */
void mqtt_update_status(const char *zustand, int prozent, const char *text);
