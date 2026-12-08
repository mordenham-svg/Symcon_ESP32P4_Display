/*
 * Update-Webseite: GET /  -> Seite mit Version und Upload
 *                  POST /update (Rohdaten der .bin) -> OTA, danach Neustart
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "web.h"
#include "fw_update.h"
#include "zugang.h"
#include "ui.h"
#include "anzeige_lock.h"
#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "board.h"
#include "esp_app_format.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "mbedtls/base64.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "web";

#define BENUTZER "admin"
#define PUFFER   4096
#define PROBE_S  300   /* ohne WLAN nach dem Update: nach 5 min Neustart -> alte Version */

static httpd_handle_t s_server;
static char s_auth[128];   /* erwarteter Header "Basic ...", "" = ohne Passwort */

/* ------------------------------------------------------------------ Hilfen */

static bool angemeldet(httpd_req_t *req)
{
    if (!s_auth[0]) {
        return true;
    }
    char h[160];
    if (httpd_req_get_hdr_value_str(req, "Authorization", h, sizeof(h)) == ESP_OK && strcmp(h, s_auth) == 0) {
        return true;
    }
    httpd_resp_set_status(req, "401 Unauthorized");
    httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"Wanddisplay\", charset=\"UTF-8\"");
    httpd_resp_sendstr(req, "Anmeldung erforderlich (Benutzer admin, Passwort aus der Einrichtung am Display).");
    return false;
}

static void anzeige(const char *text)
{
    if (anzeige_sperren(1000)) {
        ui_meldung(text);
        anzeige_freigeben();
    }
}

/* ------------------------------------------------------------------ Seite */

static const char SEITE_A[] =
"<!DOCTYPE html><html lang=de><head><meta charset=utf-8>"
"<meta name=viewport content='width=device-width,initial-scale=1'>"
"<title>Wanddisplay</title><style>"
"body{font-family:system-ui,sans-serif;background:#101418;color:#e8eaed;max-width:560px;margin:2em auto;padding:0 1em}"
"h1{font-weight:600}table{border-collapse:collapse;margin-bottom:1.5em}td{padding:.25em 1em .25em 0}"
"td:first-child{color:#8a939e}.box{background:#2a3038;border-radius:14px;padding:1.2em}"
"button{background:#f2b33d;color:#1a1a1a;border:0;border-radius:10px;padding:.7em 1.4em;font-size:1em;margin-top:1em}"
"button:disabled{opacity:.4}progress{width:100%;height:1.2em;margin-top:1em}#m{margin-top:1em}"
".w{color:#f2b33d}</style></head><body><h1>Wanddisplay</h1><table>";

static const char SEITE_B[] =
"</table><div class=box><b>Firmware aktualisieren</b>"
"<p>Datei <code>" BOARD_BIN_DATEI "</code> auswählen.</p>"
"<input type=file id=f accept='.bin'><br><button id=b onclick=los()>Hochladen</button>"
"<progress id=p max=100 value=0 hidden></progress><div id=m></div></div>"
"<script>"
"function los(){var f=document.getElementById('f').files[0],m=document.getElementById('m'),"
"p=document.getElementById('p'),b=document.getElementById('b');"
"if(!f){m.textContent='Bitte eine .bin-Datei auswählen.';return}"
"b.disabled=true;p.hidden=false;m.textContent='Lade hoch …';"
"var x=new XMLHttpRequest();x.open('POST','/update');"
"x.upload.onprogress=function(e){if(e.lengthComputable)p.value=e.loaded*100/e.total};"
"x.onload=function(){m.textContent=x.responseText;if(x.status==200){"
"setTimeout(function(){location.reload()},20000)}else b.disabled=false};"
"x.onerror=function(){m.textContent='Verbindung abgebrochen.';b.disabled=false};"
"x.send(f)}"
"</script></body></html>";

static esp_err_t seite(httpd_req_t *req)
{
    if (!angemeldet(req)) {
        return ESP_OK;
    }
    const esp_app_desc_t *d = esp_app_get_description();
    const esp_partition_t *p = esp_ota_get_running_partition();
    char z[640];
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_send_chunk(req, SEITE_A, HTTPD_RESP_USE_STRLEN);
    snprintf(z, sizeof(z),
             "<tr><td>Modell</td><td>%s</td></tr>"
             "<tr><td>Version</td><td>%s</td></tr>"
             "<tr><td>Erstellt</td><td>%s %s</td></tr>"
             "<tr><td>ESP-IDF</td><td>%s</td></tr>"
             "<tr><td>Partition</td><td>%s</td></tr>"
             "<tr><td>Topic</td><td>%s</td></tr>"
             "<tr><td>Laufzeit</td><td>%lld min</td></tr>%s",
             BOARD_MODELL, d->version, d->date, d->time, d->idf_ver, p ? p->label : "?", g_zugang.topic,
             esp_timer_get_time() / 60000000LL,
             s_auth[0] ? "" : "<tr><td></td><td class=w>Ohne Passwort – in der Einrichtung am Display festlegen.</td></tr>");
    httpd_resp_send_chunk(req, z, HTTPD_RESP_USE_STRLEN);
    httpd_resp_send_chunk(req, SEITE_B, HTTPD_RESP_USE_STRLEN);
    return httpd_resp_send_chunk(req, NULL, 0);
}

/* ------------------------------------------------------------------ Update */

static void neustart_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
}

/* nur nach update_belegen(): gibt die gemeinsame Sperre wieder frei */
static esp_err_t fehler(httpd_req_t *req, esp_ota_handle_t ota, const char *text)
{
    ESP_LOGE(TAG, "Update abgebrochen: %s", text);
    if (ota) {
        esp_ota_abort(ota);
    }
    anzeige(NULL);
    update_freigeben();
    httpd_resp_set_status(req, "400 Bad Request");
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(req, text);
}

static esp_err_t update(httpd_req_t *req)
{
    if (!angemeldet(req)) {
        return ESP_OK;
    }
    /* gemeinsame Sperre mit dem Update per MQTT (fw_update.c) */
    if (!update_belegen()) {
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_set_type(req, "text/plain; charset=utf-8");
        return httpd_resp_sendstr(req, "Update läuft bereits.");
    }
    const esp_partition_t *ziel = esp_ota_get_next_update_partition(NULL);
    if (!ziel) {
        return fehler(req, 0, "Keine Update-Partition vorhanden (Partitionstabelle einmal per USB flashen).");
    }
    if (req->content_len < 64 * 1024 || req->content_len > ziel->size) {
        return fehler(req, 0, "Die Datei hat nicht die passende Größe für eine Firmware.");
    }
    ESP_LOGI(TAG, "Update: %d Byte nach %s", req->content_len, ziel->label);

    char *puf = malloc(PUFFER);
    if (!puf) {
        return fehler(req, 0, "Zu wenig Speicher.");
    }
    esp_ota_handle_t ota = 0;
    int rest = req->content_len, gesamt = req->content_len, geschrieben = 0, letzte_anzeige = -1;
    bool kopf_geprueft = false;
    esp_err_t e;

    anzeige("Firmware-Update …");
    while (rest > 0) {
        int n = httpd_req_recv(req, puf, rest < PUFFER ? rest : PUFFER);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (n <= 0) {
            free(puf);
            return fehler(req, ota, "Übertragung abgebrochen.");
        }
        if (!kopf_geprueft) {
            /* Kopf pruefen: richtige Firmware fuer dieses Display? */
            size_t off = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
            if (n < (int)(off + sizeof(esp_app_desc_t)) || (uint8_t)puf[0] != ESP_IMAGE_HEADER_MAGIC) {
                free(puf);
                return fehler(req, 0, "Das ist keine ESP32-Firmware (.bin).");
            }
            const esp_app_desc_t *neu = (const esp_app_desc_t *)(puf + off);
            /* Projektname je Board: "wanddisplay" (5"), "wanddisplay-4b" (4B), "wanddisplay-7" usw. */
            if (strcmp(neu->project_name, esp_app_get_description()->project_name) != 0) {
                char projekt[sizeof(neu->project_name)];
                strlcpy(projekt, neu->project_name, sizeof(projekt));
                free(puf);
                const char *fuer = board_projekt_display(projekt);
                if (fuer) {
                    char text[160];
                    snprintf(text, sizeof(text), "Diese Firmware ist für %s, dieses Gerät ist ein " BOARD_NAME ".",
                             fuer);
                    return fehler(req, 0, text);
                }
                return fehler(req, 0, "Die Firmware gehört nicht zum Wanddisplay.");
            }
            ESP_LOGI(TAG, "neue Version %s (%s %s)", neu->version, neu->date, neu->time);
            e = esp_ota_begin(ziel, OTA_WITH_SEQUENTIAL_WRITES, &ota);
            if (e != ESP_OK) {
                free(puf);
                return fehler(req, 0, "Update konnte nicht gestartet werden.");
            }
            kopf_geprueft = true;
        }
        e = esp_ota_write(ota, puf, n);
        if (e != ESP_OK) {
            free(puf);
            return fehler(req, ota, "Schreiben in den Flash fehlgeschlagen.");
        }
        rest -= n;
        geschrieben += n;
        int prozent = (int)((int64_t)geschrieben * 100 / gesamt);
        if (prozent / 10 != letzte_anzeige) {
            letzte_anzeige = prozent / 10;
            char t[48];
            snprintf(t, sizeof(t), "Firmware-Update %d %%", prozent);
            anzeige(t);
        }
    }
    free(puf);

    e = esp_ota_end(ota);
    if (e != ESP_OK) {
        anzeige(NULL);
        update_freigeben();
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, e == ESP_ERR_OTA_VALIDATE_FAILED
                                       ? "Firmware ist beschädigt (Prüfsumme falsch)."
                                       : "Update konnte nicht abgeschlossen werden.");
    }
    if (esp_ota_set_boot_partition(ziel) != ESP_OK) {
        return fehler(req, 0, "Startpartition konnte nicht gesetzt werden.");
    }
    ESP_LOGI(TAG, "Update fertig, Neustart");
    anzeige("Update fertig – Neustart …");
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_sendstr(req, "Update erfolgreich. Das Display startet neu, die Seite lädt in etwa 20 s neu.");
    xTaskCreate(neustart_task, "neustart", 2048, NULL, 5, NULL);
    return ESP_OK;
}

/* ------------------------------------------------------------------ Start */

void web_start(void)
{
    if (s_server) {
        return;
    }
    if (g_zugang.web_pass[0]) {
        char klar[80];
        size_t len = 0;
        int n = snprintf(klar, sizeof(klar), BENUTZER ":%s", g_zugang.web_pass);
        strcpy(s_auth, "Basic ");
        mbedtls_base64_encode((unsigned char *)s_auth + 6, sizeof(s_auth) - 6, &len,
                              (const unsigned char *)klar, n);
        s_auth[6 + len] = 0;
    }

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 8192;
    cfg.recv_wait_timeout = 20;
    if (httpd_start(&s_server, &cfg) != ESP_OK) {
        ESP_LOGE(TAG, "Webserver startet nicht");
        return;
    }
    const httpd_uri_t u_seite = { .uri = "/", .method = HTTP_GET, .handler = seite };
    const httpd_uri_t u_update = { .uri = "/update", .method = HTTP_POST, .handler = update };
    httpd_register_uri_handler(s_server, &u_seite);
    httpd_register_uri_handler(s_server, &u_update);
    ESP_LOGI(TAG, "Update-Webseite bereit%s", s_auth[0] ? " (mit Passwort)" : " (OHNE Passwort)");
}

/* ------------------------------------------------------------------ Rueckfall */

static bool s_probe;

static void probe_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(PROBE_S * 1000));
    if (s_probe) {
        ESP_LOGE(TAG, "neue Firmware kommt nicht ins WLAN - zurueck zur alten Version");
        esp_ota_mark_app_invalid_rollback_and_reboot();
    }
    vTaskDelete(NULL);
}

void web_ota_pruefen(void)
{
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK &&
        st == ESP_OTA_IMG_PENDING_VERIFY) {
        ESP_LOGW(TAG, "neue Firmware laeuft auf Probe");
        s_probe = true;
        xTaskCreate(probe_task, "ota_probe", 2048, NULL, 2, NULL);
    }
}

void web_ota_bestaetigen(void)
{
    if (s_probe) {
        s_probe = false;
        esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "neue Firmware bestaetigt");
    }
}
