#include <string.h>
#include <stdio.h>
#include "zugang.h"
#include "nvs.h"
#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "zugang";
static const char *NS = "zugang";

zugang_t g_zugang;

static void vorbelegen(zugang_t *z)
{
    memset(z, 0, sizeof(*z));
    strlcpy(z->ssid, CONFIG_WD_WLAN_SSID, sizeof(z->ssid));
    strlcpy(z->wlan_pass, CONFIG_WD_WLAN_PASS, sizeof(z->wlan_pass));
    strlcpy(z->server, CONFIG_WD_MQTT_SERVER, sizeof(z->server));
    z->port = CONFIG_WD_MQTT_PORT;
    strlcpy(z->mqtt_user, CONFIG_WD_MQTT_USER, sizeof(z->mqtt_user));
    strlcpy(z->mqtt_pass, CONFIG_WD_MQTT_PASS, sizeof(z->mqtt_pass));
    strlcpy(z->topic, CONFIG_WD_TOPIC, sizeof(z->topic));
    z->web_pass[0] = 0;
}

static void lesen(nvs_handle_t h, const char *key, char *ziel, size_t n)
{
    size_t len = n;
    if (nvs_get_str(h, key, ziel, &len) != ESP_OK) {
        /* Vorbelegung behalten */
    }
}

bool zugang_laden(void)
{
    vorbelegen(&g_zugang);

    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) {
        ESP_LOGI(TAG, "noch keine Zugangsdaten gespeichert");
        return false;
    }
    uint8_t gueltig = 0;
    nvs_get_u8(h, "gueltig", &gueltig);
    if (gueltig) {
        lesen(h, "ssid", g_zugang.ssid, sizeof(g_zugang.ssid));
        lesen(h, "wpass", g_zugang.wlan_pass, sizeof(g_zugang.wlan_pass));
        lesen(h, "server", g_zugang.server, sizeof(g_zugang.server));
        lesen(h, "muser", g_zugang.mqtt_user, sizeof(g_zugang.mqtt_user));
        lesen(h, "mpass", g_zugang.mqtt_pass, sizeof(g_zugang.mqtt_pass));
        lesen(h, "topic", g_zugang.topic, sizeof(g_zugang.topic));
        lesen(h, "webpw", g_zugang.web_pass, sizeof(g_zugang.web_pass));
        int32_t port = g_zugang.port;
        nvs_get_i32(h, "port", &port);
        g_zugang.port = port;
    }
    nvs_close(h);
    return gueltig != 0;
}

bool zugang_speichern(const zugang_t *z)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    esp_err_t e = ESP_OK;
    e |= nvs_set_str(h, "ssid", z->ssid);
    e |= nvs_set_str(h, "wpass", z->wlan_pass);
    e |= nvs_set_str(h, "server", z->server);
    e |= nvs_set_i32(h, "port", z->port);
    e |= nvs_set_str(h, "muser", z->mqtt_user);
    e |= nvs_set_str(h, "mpass", z->mqtt_pass);
    e |= nvs_set_str(h, "topic", z->topic);
    e |= nvs_set_str(h, "webpw", z->web_pass);
    e |= nvs_set_u8(h, "gueltig", 1);
    e |= nvs_commit(h);
    nvs_close(h);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "Speichern fehlgeschlagen");
        return false;
    }
    ESP_LOGI(TAG, "gespeichert: WLAN \"%s\", MQTT %s:%d, Topic %s", z->ssid, z->server, z->port, z->topic);
    return true;
}

void zugang_mqtt_uri(char *out, int n)
{
    if (strstr(g_zugang.server, "://")) {
        strlcpy(out, g_zugang.server, n);   /* komplette URI eingetragen */
    } else {
        snprintf(out, n, "mqtt://%s:%d", g_zugang.server, g_zugang.port);
    }
}

/* ---------------------------------------------------- Ausrichtung */

static const char *NS_ANZEIGE = "anzeige";

bool ausrichtung_laden(bool standard)
{
    nvs_handle_t h;
    if (nvs_open(NS_ANZEIGE, NVS_READONLY, &h) != ESP_OK) {
        return standard;   /* noch nie gespeichert */
    }
    uint8_t quer = standard ? 1 : 0;
    nvs_get_u8(h, "quer", &quer);
    nvs_close(h);
    return quer != 0;
}

bool ausrichtung_speichern(bool quer)
{
    nvs_handle_t h;
    if (nvs_open(NS_ANZEIGE, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGE(TAG, "Ausrichtung: NVS nicht verfuegbar");
        return false;
    }
    esp_err_t e = nvs_set_u8(h, "quer", quer ? 1 : 0);
    if (e == ESP_OK) {
        e = nvs_commit(h);
    }
    nvs_close(h);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "Ausrichtung speichern fehlgeschlagen (%s)", esp_err_to_name(e));
        return false;
    }
    ESP_LOGI(TAG, "Ausrichtung gespeichert: %s", quer ? "quer" : "hoch");
    return true;
}
