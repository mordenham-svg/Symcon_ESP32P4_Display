#include <stdlib.h>
#include <sys/time.h>
#include "zeit.h"
#include "esp_netif_sntp.h"
#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "zeit";

static volatile bool s_sntp_ok;
static volatile bool s_gueltig;

static void synchronisiert(struct timeval *tv)
{
    (void)tv;
    if (!s_sntp_ok) {
        ESP_LOGI(TAG, "Uhrzeit vom Zeitserver uebernommen");
    }
    s_sntp_ok = true;
    s_gueltig = true;
}

void zeit_start(void)
{
    setenv("TZ", CONFIG_WD_ZEITZONE, 1);
    tzset();

    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG(CONFIG_WD_NTP_SERVER);
    cfg.sync_cb = synchronisiert;
    cfg.start = true;
    if (esp_netif_sntp_init(&cfg) != ESP_OK) {
        ESP_LOGW(TAG, "SNTP konnte nicht gestartet werden");
    }
}

bool zeit_gueltig(void)
{
    return s_gueltig;
}

void zeit_von_symcon(time_t unix)
{
    if (s_sntp_ok || unix < 1700000000) {
        return;
    }
    struct timeval tv = { .tv_sec = unix, .tv_usec = 0 };
    settimeofday(&tv, NULL);
    if (!s_gueltig) {
        ESP_LOGI(TAG, "Uhrzeit von IP-Symcon uebernommen");
    }
    s_gueltig = true;
}
