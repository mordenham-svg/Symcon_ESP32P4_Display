#include "steuerung.h"
#include "esp_log.h"

static const char *TAG = "steuerung";

void steuerung_init(void)
{
    ESP_LOGI(TAG, "Platzhalter-Steuerung aktiv (noch kein Shelly/Home Assistant angebunden)");
}

void steuerung_schalten(int kanal, bool an)
{
    /* TODO: hier Shelly-RPC, MQTT oder Relais ansteuern */
    ESP_LOGI(TAG, "Licht %d -> %s", kanal + 1, an ? "AN" : "AUS");
}
