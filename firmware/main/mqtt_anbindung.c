#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "mqtt_anbindung.h"
#include "mqtt_client.h"
#include "esp_log.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "cJSON.h"
#include "bsp/esp-bsp.h"
#include "anzeige_lock.h"
#include "board.h"
#include "einstellungen.h"
#include "fw_update.h"
#include "ui.h"
#include "zugang.h"
#include "zeit.h"

static const char *TAG = "mqtt";

/* Konfiguration mit vielen Kacheln; deckt auch Kalender (~3 KB) und Energie
 * (~2 KB) ab. Groessere Nachrichten kommen in Stuecken von buffer.size. */
#define MAX_NACHRICHT (96 * 1024)

static esp_mqtt_client_handle_t s_client;
static volatile bool s_verbunden;
static char s_topic_status[96];
static char *s_puffer;              /* PSRAM, setzt gestueckelte Nachrichten zusammen */
static char s_topic_akt[128];
static bool s_verwerfen;

static void topic(char *out, size_t n, const char *rest)
{
    snprintf(out, n, "%s/%s", g_zugang.topic, rest);
}

static void wert_auswerten(int id, const char *json)
{
    cJSON *w = cJSON_Parse(json);
    if (!w) {
        return;
    }
    const cJSON *t = cJSON_GetObjectItem(w, "t");
    const cJSON *v = cJSON_GetObjectItem(w, "v");
    const cJSON *an = cJSON_GetObjectItem(w, "an");
    /* f/s nur, wenn eine Zustandsregel Farbe bzw. Symbol setzt */
    const cJSON *f = cJSON_GetObjectItem(w, "f");
    const cJSON *s = cJSON_GetObjectItem(w, "s");
    if (anzeige_sperren(1000)) {
        ui_wert_setzen(id, cJSON_IsString(t) ? t->valuestring : "",
                       cJSON_IsTrue(an), cJSON_IsNumber(v) ? (float)v->valuedouble : 0.0f,
                       cJSON_IsNumber(f) && f->valuedouble >= 0 ? (int32_t)f->valuedouble : -1,
                       cJSON_IsString(s) ? s->valuestring : NULL);
        anzeige_freigeben();
    }
    cJSON_Delete(w);
}

/* trend/<id>, energie/<id>, kalender/<id>, diagramm/<id>, spotify/<id>[/liste], werte/<id>, wetter/<id>,
 * heizung/<id>: JSON ausserhalb der Sperre lesen,
 * dann im LVGL-Kontext an ui.c weitergeben */
static void paket_weiterleiten(int id, const char *json, void (*ziel)(int, const cJSON *))
{
    cJSON *p = cJSON_Parse(json);
    if (!p) {
        ESP_LOGW(TAG, "Paket fuer Kachel %d ist kein gueltiges JSON", id);
        return;
    }
    if (anzeige_sperren(1000)) {
        ziel(id, p);
        anzeige_freigeben();
    }
    cJSON_Delete(p);
}

static void nachricht(const char *top, const char *daten)
{
    size_t bl = strlen(g_zugang.topic);
    if (strncmp(top, g_zugang.topic, bl) != 0 || top[bl] != '/') {
        return;
    }
    const char *rest = top + bl + 1;
    if (strcmp(rest, "config") == 0) {
        ESP_LOGI(TAG, "Konfiguration empfangen (%u Byte)", (unsigned)strlen(daten));
        if (anzeige_sperren(2000)) {
            ui_konfig_uebernehmen(daten);
            anzeige_freigeben();
        }
    } else if (strcmp(rest, "kopf") == 0) {
        cJSON *k = cJSON_Parse(daten);
        if (k) {
            const cJSON *temp = cJSON_GetObjectItem(k, "temp");
            const cJSON *txt = cJSON_GetObjectItem(k, "text");   /* nur wenn belegt */
            const cJSON *zeit = cJSON_GetObjectItem(k, "zeit");
            if (cJSON_IsNumber(zeit)) {
                zeit_von_symcon((time_t)zeit->valuedouble);
            }
            if (anzeige_sperren(1000)) {
                ui_kopf_setzen(cJSON_IsString(temp) ? temp->valuestring : "",
                               cJSON_IsString(txt) ? txt->valuestring : "");
                anzeige_freigeben();
            }
            cJSON_Delete(k);
        }
    } else if (strncmp(rest, "wert/", 5) == 0) {
        wert_auswerten(atoi(rest + 5), daten);
    } else if (strncmp(rest, "trend/", 6) == 0) {
        paket_weiterleiten(atoi(rest + 6), daten, ui_trend_setzen);
    } else if (strncmp(rest, "energie/", 8) == 0) {
        paket_weiterleiten(atoi(rest + 8), daten, ui_energie_setzen);
    } else if (strncmp(rest, "kalender/", 9) == 0) {
        paket_weiterleiten(atoi(rest + 9), daten, ui_kalender_setzen);
    } else if (strncmp(rest, "diagramm/", 9) == 0) {
        paket_weiterleiten(atoi(rest + 9), daten, ui_diagramm_setzen);
    } else if (strncmp(rest, "werte/", 6) == 0) {
        paket_weiterleiten(atoi(rest + 6), daten, ui_werte_setzen);
    } else if (strncmp(rest, "wetter/", 7) == 0) {
        paket_weiterleiten(atoi(rest + 7), daten, ui_wetter_setzen);
    } else if (strncmp(rest, "heizung/", 8) == 0) {
        paket_weiterleiten(atoi(rest + 8), daten, ui_heizung_setzen);
    } else if (strcmp(rest, "update") == 0) {
        /* Firmware-Update-Auftrag (docs/schnittstelle-firmware-update.md 2.1) */
        fw_update_auftrag(daten);
    } else if (strncmp(rest, "spotify/", 8) == 0) {
        /* spotify/<id> = Zustand, spotify/<id>/liste = Geraete/Favoriten */
        char *ende = NULL;
        long id = strtol(rest + 8, &ende, 10);
        if (ende == rest + 8) {
            return;
        }
        if (*ende == 0) {
            paket_weiterleiten((int)id, daten, ui_spotify_setzen);
        } else if (strcmp(ende, "/liste") == 0) {
            paket_weiterleiten((int)id, daten, ui_spotify_liste_setzen);
        }
    }
}

static void ereignis(void *arg, esp_event_base_t basis, int32_t id, void *ev_daten)
{
    esp_mqtt_event_handle_t ev = ev_daten;
    char t[128];

    switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "verbunden");
        s_verbunden = true;
        topic(t, sizeof(t), "config");
        esp_mqtt_client_subscribe(s_client, t, 1);
        topic(t, sizeof(t), "kopf");
        esp_mqtt_client_subscribe(s_client, t, 0);
        topic(t, sizeof(t), "wert/#");
        esp_mqtt_client_subscribe(s_client, t, 0);
        /* Etappe Kacheln 2: Trend, Energie, Kalender (QoS 0) */
        topic(t, sizeof(t), "trend/#");
        esp_mqtt_client_subscribe(s_client, t, 0);
        topic(t, sizeof(t), "energie/#");
        esp_mqtt_client_subscribe(s_client, t, 0);
        topic(t, sizeof(t), "kalender/#");
        esp_mqtt_client_subscribe(s_client, t, 0);
        /* Etappe Kacheln 3: Balken-/Liniendiagramm (QoS 0) */
        topic(t, sizeof(t), "diagramm/#");
        esp_mqtt_client_subscribe(s_client, t, 0);
        /* Etappe Kacheln 4: Spotify-Zustand und -Listen (QoS 0) */
        topic(t, sizeof(t), "spotify/#");
        esp_mqtt_client_subscribe(s_client, t, 0);
        /* Etappe Kacheln 5: Werte-Kachel (QoS 0) */
        topic(t, sizeof(t), "werte/#");
        esp_mqtt_client_subscribe(s_client, t, 0);
        /* Etappe Kacheln 6: Wetter (QoS 0) */
        topic(t, sizeof(t), "wetter/#");
        esp_mqtt_client_subscribe(s_client, t, 0);
        /* Etappe Kacheln 7: Heizung (QoS 0) */
        topic(t, sizeof(t), "heizung/#");
        esp_mqtt_client_subscribe(s_client, t, 0);
        /* Etappe 8: Firmware-Update-Auftrag (QoS 1, nicht retained) */
        topic(t, sizeof(t), "update");
        esp_mqtt_client_subscribe(s_client, t, 1);
        esp_mqtt_client_publish(s_client, s_topic_status, "online", 0, 1, 1);
        topic(t, sizeof(t), "hallo");
        {
            /* Modell, Firmware-Version und aktuelle Ausrichtung melden;
             * Symcon schickt daraufhin die Konfiguration */
            cJSON *h = cJSON_CreateObject();
            cJSON_AddStringToObject(h, "modell", BOARD_MODELL);
            cJSON_AddStringToObject(h, "version", esp_app_get_description()->version);
            cJSON_AddStringToObject(h, "ausrichtung", g_einst.quer ? "quer" : "hoch");
            char *nutzlast = cJSON_PrintUnformatted(h);
            esp_mqtt_client_publish(s_client, t, nutzlast ? nutzlast : "1", 0, 1, 0);
            cJSON_free(nutzlast);
            cJSON_Delete(h);
        }
        break;

    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "getrennt");
        s_verbunden = false;
        break;

    case MQTT_EVENT_DATA:
        /* grosse Nachrichten kommen in Stuecken; das Topic steht nur im ersten */
        if (ev->current_data_offset == 0) {
            int n = ev->topic_len < (int)sizeof(s_topic_akt) - 1 ? ev->topic_len : (int)sizeof(s_topic_akt) - 1;
            memcpy(s_topic_akt, ev->topic, n);
            s_topic_akt[n] = 0;
            s_verwerfen = ev->total_data_len >= MAX_NACHRICHT;
            if (s_verwerfen) {
                ESP_LOGE(TAG, "Nachricht zu gross (%d Byte): %s", ev->total_data_len, s_topic_akt);
            }
        }
        if (s_verwerfen) {
            break;
        }
        memcpy(s_puffer + ev->current_data_offset, ev->data, ev->data_len);
        if (ev->current_data_offset + ev->data_len >= ev->total_data_len) {
            s_puffer[ev->total_data_len] = 0;
            nachricht(s_topic_akt, s_puffer);
        }
        break;

    default:
        break;
    }
}

void mqtt_start(void)
{
    s_puffer = heap_caps_malloc(MAX_NACHRICHT, MALLOC_CAP_SPIRAM);
    topic(s_topic_status, sizeof(s_topic_status), "status");

    static char uri[128];
    zugang_mqtt_uri(uri, sizeof(uri));

    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = uri,
        .credentials.username = g_zugang.mqtt_user[0] ? g_zugang.mqtt_user : NULL,
        .credentials.authentication.password = g_zugang.mqtt_pass[0] ? g_zugang.mqtt_pass : NULL,
        .session.last_will = {
            .topic = s_topic_status,
            .msg = "offline",
            .qos = 1,
            .retain = 1,
        },
        .network.reconnect_timeout_ms = 3000,   /* schnell nach WLAN-Verbindung */
        .buffer.size = 8192,
        .task.stack_size = 8192,
    };
    s_client = esp_mqtt_client_init(&cfg);
    esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, ereignis, NULL);
    esp_mqtt_client_start(s_client);
    ESP_LOGI(TAG, "Server %s, Topic %s", uri, g_zugang.topic);
}

bool mqtt_verbunden(void)
{
    return s_verbunden;
}

void mqtt_aktion(int kachel_id, const char *wert)
{
    if (!s_verbunden) {
        return;
    }
    char t[128], rest[24];
    snprintf(rest, sizeof(rest), "aktion/%d", kachel_id);
    topic(t, sizeof(t), rest);
    esp_mqtt_client_enqueue(s_client, t, wert, 0, 1, 0, true);
}

void mqtt_anwesenheit(bool da)
{
    if (!s_verbunden) {
        return;
    }
    char t[128];
    topic(t, sizeof(t), "anwesenheit");
    esp_mqtt_client_enqueue(s_client, t, da ? "1" : "0", 0, 1, 1, true);
}

void mqtt_update_status(const char *zustand, int prozent, const char *text)
{
    if (!s_verbunden) {
        return;
    }
    char t[128];
    topic(t, sizeof(t), "update/status");
    cJSON *st = cJSON_CreateObject();
    cJSON_AddStringToObject(st, "zustand", zustand);
    cJSON_AddNumberToObject(st, "prozent", prozent);
    cJSON_AddStringToObject(st, "text", text ? text : "");
    char *nutzlast = cJSON_PrintUnformatted(st);
    if (nutzlast) {
        /* direkt senden (nicht einreihen): "fertig" muss vor dem Neustart raus */
        esp_mqtt_client_publish(s_client, t, nutzlast, 0, 0, 0);
        cJSON_free(nutzlast);
    }
    cJSON_Delete(st);
}
