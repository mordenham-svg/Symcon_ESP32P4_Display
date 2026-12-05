#pragma once
#include <stdbool.h>

/* WLAN über den ESP32-C6 (esp_hosted / esp_wifi_remote) */
void wlan_start(void);
bool wlan_verbunden(void);
