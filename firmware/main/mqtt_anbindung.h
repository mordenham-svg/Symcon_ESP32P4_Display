#pragma once
#include <stdbool.h>

/* MQTT-Verbindung zu IP-Symcon (Topics siehe Wanddisplay/module.php) */
void mqtt_start(void);
bool mqtt_verbunden(void);

/* Display -> Symcon */
void mqtt_aktion(int kachel_id, const char *wert);
void mqtt_anwesenheit(bool da);
