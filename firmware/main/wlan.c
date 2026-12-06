#include <string.h>
#include <stdlib.h>
#include "wlan.h"
#include "zeit.h"
#include "web.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "wlan";

#define MAX_NETZE 32

static volatile bool s_verbunden;
static volatile bool s_hat_ziel;     /* SSID eingetragen -> verbinden */
static volatile bool s_sucht;        /* waehrend der Suche nicht neu verbinden */

static void ereignis(void *arg, esp_event_base_t basis, int32_t id, void *daten)
{
    if (basis == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (s_hat_ziel) {
            esp_wifi_connect();
        }
    } else if (basis == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_verbunden = false;
        if (s_hat_ziel && !s_sucht) {
            ESP_LOGW(TAG, "getrennt, neuer Versuch");
            esp_wifi_connect();
        }
    } else if (basis == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *ip = (const ip_event_got_ip_t *)daten;
        ESP_LOGI(TAG, "verbunden, IP " IPSTR, IP2STR(&ip->ip_info.ip));
        s_verbunden = true;
        web_start();
        web_ota_bestaetigen();
    }
}

void wlan_start(const char *ssid, const char *pass)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, ereignis, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, ereignis, NULL, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    zeit_start();

    s_hat_ziel = ssid && ssid[0];
    if (s_hat_ziel) {
        wifi_config_t wc = {0};
        strlcpy((char *)wc.sta.ssid, ssid, sizeof(wc.sta.ssid));
        strlcpy((char *)wc.sta.password, pass, sizeof(wc.sta.password));
        wc.sta.threshold.authmode = strlen(pass) ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
        ESP_LOGI(TAG, "verbinde mit \"%s\"", ssid);
    } else {
        ESP_LOGI(TAG, "kein WLAN eingetragen, nur Suche");
    }
    ESP_ERROR_CHECK(esp_wifi_start());
}

bool wlan_verbunden(void)
{
    return s_verbunden;
}

static int nach_empfang(const void *a, const void *b)
{
    return ((const wifi_ap_record_t *)b)->rssi - ((const wifi_ap_record_t *)a)->rssi;
}

static void such_task(void *arg)
{
    wlan_suche_cb_t cb = (wlan_suche_cb_t)arg;
    s_sucht = true;
    if (!s_verbunden) {
        esp_wifi_disconnect();   /* laufenden Verbindungsversuch abbrechen */
    }

    uint16_t n = 0;
    wifi_ap_record_t *ap = calloc(MAX_NETZE, sizeof(wifi_ap_record_t));
    char *liste = calloc(MAX_NETZE, 34);
    int anzahl = 0;

    if (ap && liste && esp_wifi_scan_start(NULL, true) == ESP_OK) {
        n = MAX_NETZE;
        esp_wifi_scan_get_ap_records(&n, ap);
        qsort(ap, n, sizeof(ap[0]), nach_empfang);
        for (int i = 0; i < n; i++) {
            const char *s = (const char *)ap[i].ssid;
            if (!s[0]) {
                continue;   /* verstecktes Netz */
            }
            /* doppelte SSIDs (mehrere Access Points) nur einmal */
            bool doppelt = false;
            for (int j = 0; j < i; j++) {
                if (strcmp(s, (const char *)ap[j].ssid) == 0) {
                    doppelt = true;
                    break;
                }
            }
            if (doppelt) {
                continue;
            }
            if (anzahl) {
                strcat(liste, "\n");
            }
            strcat(liste, s);
            anzahl++;
        }
        ESP_LOGI(TAG, "%d Netz(e) gefunden", anzahl);
    } else {
        ESP_LOGW(TAG, "Suche fehlgeschlagen");
    }

    s_sucht = false;
    if (s_hat_ziel && !s_verbunden) {
        esp_wifi_connect();
    }
    cb(liste ? liste : "", anzahl);
    free(liste);
    free(ap);
    vTaskDelete(NULL);
}

void wlan_suchen(wlan_suche_cb_t cb)
{
    if (s_sucht) {
        return;
    }
    xTaskCreate(such_task, "wlan_suche", 4096, (void *)cb, 3, NULL);
}
