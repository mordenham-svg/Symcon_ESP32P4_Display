/*
 * Firmware-Update per MQTT-Auftrag (docs/schnittstelle-firmware-update.md 2 und 6)
 *
 * Ablauf wie POST /update in web.c, nur holt das Display die .bin selbst:
 *   Auftrag prüfen -> Sperre belegen -> Task: HTTP-Abruf, Kopf prüfen,
 *   esp_ota_write, SHA-256 mitrechnen -> Größe/Prüfsumme vergleichen ->
 *   esp_ota_end, Startpartition setzen -> "fertig" melden -> Neustart.
 * Bei jedem Fehler: esp_ota_abort, alte Firmware bleibt, Sperre wird frei.
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <ctype.h>
#include "fw_update.h"
#include "mqtt_anbindung.h"
#include "bild_abruf.h"
#include "ui.h"
#include "anzeige_lock.h"
#include "board.h"
#include "cJSON.h"
#include "esp_http_client.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "mbedtls/sha256.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "fw_update";

#define PUFFER          4096
#define HTTP_TIMEOUT_MS 20000
#define TASK_STACK      8192
#define URL_MAX         256
#define GROESSE_MIN     (64 * 1024)
#define WACH_US         1000000LL   /* Display spätestens jede Sekunde wach halten */

typedef struct {
    char    url[URL_MAX];
    char    version[33];
    uint8_t sha[32];
    int     groesse;
    int     teil;     /* Bytes je Abruf (0 = ganze Datei in einem Abruf) */
} auftrag_t;

static atomic_bool s_belegt;

/* ------------------------------------------------------------------ Sperre */

bool update_belegen(void)
{
    bool frei = false;
    return atomic_compare_exchange_strong(&s_belegt, &frei, true);
}

void update_freigeben(void)
{
    atomic_store(&s_belegt, false);
}

/* ------------------------------------------------------------------ Hilfen */

/* Meldung am Display (NULL = ausblenden); hält das Display dabei wach */
static void anzeige(const char *text)
{
    if (anzeige_sperren(1000)) {
        ui_meldung(text);
        if (text) {
            lv_display_trigger_activity(NULL);
        }
        anzeige_freigeben();
    }
}

static void status(const char *zustand, int prozent, const char *text)
{
    ESP_LOGI(TAG, "%s %d %%: %s", zustand, prozent, text);
    mqtt_update_status(zustand, prozent, text);
}

static int hex_wert(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)tolower((unsigned char)c);
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* 64 Hex-Zeichen -> 32 Byte; false bei falschem Format */
static bool hex_lesen(const char *hex, uint8_t *out)
{
    if (strlen(hex) != 64) {
        return false;
    }
    for (int i = 0; i < 32; i++) {
        int h = hex_wert(hex[2 * i]), l = hex_wert(hex[2 * i + 1]);
        if (h < 0 || l < 0) {
            return false;
        }
        out[i] = (uint8_t)(h << 4 | l);
    }
    return true;
}

/* Liest bis n Byte oder Ende der Übertragung; liefert Anzahl oder -1 */
/* Liest bis zu n Byte. Zeitüberschreitungen (EAGAIN) werden einige Male
 * wiederholt; *grund bekommt den letzten Rückgabewert von esp_http_client_read
 * für die Fehlermeldung. */
static int lesen(esp_http_client_handle_t c, char *puf, int n, int *grund)
{
    int gelesen = 0, versuche = 0;
    while (gelesen < n) {
        int r = esp_http_client_read(c, puf + gelesen, n - gelesen);
        *grund = r;
        if (r == -ESP_ERR_HTTP_EAGAIN && ++versuche <= 4) {
            ESP_LOGW(TAG, "Abruf: Zeitüberschreitung, neuer Versuch %d", versuche);
            continue;
        }
        if (r <= 0) {
            break;
        }
        versuche = 0;
        gelesen += r;
    }
    return gelesen > 0 ? gelesen : (*grund < 0 ? -1 : 0);
}

/* Abruf eines Stücks öffnen: URL + "&ab=<start>&n=<laenge>" (bei a->teil > 0).
 * Liefert NULL bei Erfolg, sonst einen Fehlertext (ggf. in text). */
static const char *stueck_oeffnen(esp_http_client_handle_t c, const auftrag_t *a, int ab, int laenge,
                                  char *text, size_t text_n)
{
    char url[URL_MAX + 40];
    if (a->teil > 0) {
        snprintf(url, sizeof(url), "%s&ab=%d&n=%d", a->url, ab, laenge);
    } else {
        strlcpy(url, a->url, sizeof(url));
    }
    esp_http_client_set_url(c, url);
    if (esp_http_client_open(c, 0) != ESP_OK) {
        return "Download fehlgeschlagen (keine Verbindung)";
    }
    int64_t cl = esp_http_client_fetch_headers(c);
    int http = esp_http_client_get_status_code(c);
    if (http != 200) {
        snprintf(text, text_n, "Download fehlgeschlagen (HTTP %d)", http);
        return text;
    }
    /* Ohne Längenangabe (chunked) laden wir bis zur erwarteten Größe;
     * die Prüfsumme sichert den Inhalt ab. */
    if (cl > 0 && cl != laenge) {
        ESP_LOGE(TAG, "Content-Length %lld bei ab=%d, erwartet %d", (long long)cl, ab, laenge);
        snprintf(text, text_n, "Größe passt nicht (%lld statt %d Byte)", (long long)cl, laenge);
        return text;
    }
    return NULL;
}

/* ------------------------------------------------------------------ Task */

static void update_task(void *arg)
{
    auftrag_t *a = arg;
    char text[128];
    const char *fehler = NULL;
    esp_ota_handle_t ota = 0;
    esp_http_client_handle_t c = NULL;
    mbedtls_sha256_context sha;
    bool sha_aktiv = false;
    char *puf = NULL;

    const esp_partition_t *ziel = esp_ota_get_next_update_partition(NULL);
    if (!ziel) {
        fehler = "Keine Update-Partition";
        goto ende;
    }
    if (a->groesse < GROESSE_MIN || (uint32_t)a->groesse > ziel->size) {
        fehler = "Größe passt nicht";
        goto ende;
    }
    /* Puffer im PSRAM: der interne RAM ist knapp und wird vom WLAN gebraucht */
    puf = heap_caps_malloc(PUFFER, MALLOC_CAP_SPIRAM);
    if (!puf) {
        puf = malloc(PUFFER);
    }
    if (!puf) {
        fehler = "Zu wenig Speicher";
        goto ende;
    }

    status("start", 0, "Speicher wird vorbereitet …");
    anzeige("Firmware-Update …");

    /* Ganze Zielpartition VOR dem Download löschen (dauert einige Sekunden).
     * Würde wie bisher während des Empfangs sektorweise gelöscht, staut sich
     * beim Funkchip (C6, esp_hosted) so viel an, dass der SDIO-Treiber keinen
     * Puffer mehr bekommt und das Display neu startet (Test 10.12., bei 40/80 %). */
    if (esp_ota_begin(ziel, a->groesse, &ota) != ESP_OK) {
        ota = 0;
        fehler = "Update konnte nicht gestartet werden";
        goto ende;
    }
    status("start", 0, "Firmware wird geladen …");

    esp_http_client_config_t cfg = {
        .url = a->url,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .buffer_size = PUFFER,
        .keep_alive_enable = false,
    };
    c = esp_http_client_init(&cfg);
    if (!c) {
        fehler = "Zu wenig Speicher";
        goto ende;
    }
    ESP_LOGI(TAG, "Update: %d Byte nach %s, Stücke zu %d Byte", a->groesse, ziel->label, a->teil);

    mbedtls_sha256_init(&sha);
    sha_aktiv = true;
    mbedtls_sha256_starts(&sha, 0);

    int rest = a->groesse, geladen = 0, letzte_stufe = 0;
    int64_t zuletzt_wach = esp_timer_get_time();
    int stueck_rest = 0;
    bool offen = false;
    while (rest > 0) {
        if (stueck_rest == 0) {
            /* nächstes Stück holen (bzw. die ganze Datei bei teil = 0) */
            if (offen) {
                esp_http_client_close(c);
                offen = false;
            }
            stueck_rest = a->teil > 0 && a->teil < rest ? a->teil : rest;
            fehler = stueck_oeffnen(c, a, geladen, stueck_rest, text, sizeof(text));
            if (fehler) {
                goto ende;
            }
            offen = true;
        }
        int grund = 0;
        int wunsch = stueck_rest < PUFFER ? stueck_rest : PUFFER;
        int n = lesen(c, puf, wunsch, &grund);
        if (n <= 0) {
            ESP_LOGE(TAG, "Abruf endet bei %d von %d Byte (read %d, errno %d, komplett %d)", geladen, a->groesse,
                     grund, esp_http_client_get_errno(c), esp_http_client_is_complete_data_received(c));
            snprintf(text, sizeof(text), "Download abgebrochen bei %d von %d KB (%s %d)", geladen / 1024,
                     a->groesse / 1024, grund == 0 ? "Verbindung beendet" : "Fehler", grund == 0
                     ? esp_http_client_get_errno(c) : grund);
            fehler = text;
            goto ende;
        }
        if (geladen == 0) {
            /* Kopf prüfen: richtige Firmware für dieses Display? (wie web.c) */
            size_t off = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
            if (n < (int)(off + sizeof(esp_app_desc_t)) || (uint8_t)puf[0] != ESP_IMAGE_HEADER_MAGIC) {
                fehler = "Keine ESP32-Firmware";
                goto ende;
            }
            const esp_app_desc_t *neu = (const esp_app_desc_t *)(puf + off);
            if (neu->magic_word != ESP_APP_DESC_MAGIC_WORD) {
                fehler = "Keine ESP32-Firmware";
                goto ende;
            }
            if (strcmp(neu->project_name, esp_app_get_description()->project_name) != 0) {
                char projekt[sizeof(neu->project_name)];
                strlcpy(projekt, neu->project_name, sizeof(projekt));
                const char *fuer = board_projekt_display(projekt);
                if (fuer) {
                    snprintf(text, sizeof(text), "Firmware gehört auf %s", fuer);
                    fehler = text;
                } else {
                    fehler = "Firmware gehört nicht zum Wanddisplay";
                }
                goto ende;
            }
            if (strncmp(neu->version, a->version, sizeof(neu->version)) != 0) {
                ESP_LOGW(TAG, "Version in der Datei %.32s, erwartet %s", neu->version, a->version);
            }
            ESP_LOGI(TAG, "neue Version %.32s (%.16s %.16s)", neu->version, neu->date, neu->time);
        }
        mbedtls_sha256_update(&sha, (const unsigned char *)puf, n);
        if (esp_ota_write(ota, puf, n) != ESP_OK) {
            fehler = "Schreiben in den Flash fehlgeschlagen";
            goto ende;
        }
        rest -= n;
        geladen += n;
        stueck_rest -= n;

        int prozent = (int)((int64_t)geladen * 100 / a->groesse);
        int64_t jetzt = esp_timer_get_time();
        bool neue_stufe = prozent / 10 != letzte_stufe;
        if (neue_stufe) {
            /* höchstens alle 10 % melden; 100 % meldet "fertig" */
            letzte_stufe = prozent / 10;
            ESP_LOGI(TAG, "%d %%: interner Speicher frei %u, größter Block %u", prozent,
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
            if (prozent < 100) {
                status("laedt", prozent, "Firmware wird geladen …");
            }
        }
        if (neue_stufe || jetzt - zuletzt_wach >= WACH_US) {
            zuletzt_wach = jetzt;
            char t[48];
            snprintf(t, sizeof(t), "Firmware-Update %d %%", prozent);
            anzeige(t);
        }
    }
    uint8_t summe[32];
    mbedtls_sha256_finish(&sha, summe);
    if (memcmp(summe, a->sha, sizeof(summe)) != 0) {
        fehler = "Prüfsumme falsch";
        goto ende;
    }

    esp_err_t e = esp_ota_end(ota);
    ota = 0;   /* esp_ota_end gibt den Handle auch im Fehlerfall frei */
    if (e != ESP_OK) {
        fehler = e == ESP_ERR_OTA_VALIDATE_FAILED ? "Firmware ist beschädigt"
                                                  : "Update konnte nicht abgeschlossen werden";
        goto ende;
    }
    if (esp_ota_set_boot_partition(ziel) != ESP_OK) {
        fehler = "Startpartition konnte nicht gesetzt werden";
        goto ende;
    }

ende:
    if (sha_aktiv) {
        mbedtls_sha256_free(&sha);
    }
    if (c) {
        esp_http_client_close(c);
        esp_http_client_cleanup(c);
    }
    free(puf);
    free(a);
    if (fehler) {
        ESP_LOGE(TAG, "Update abgebrochen: %s", fehler);
        if (ota) {
            esp_ota_abort(ota);
        }
        status("fehler", 0, fehler);
        anzeige(NULL);
        update_freigeben();
        vTaskDelete(NULL);
        return;
    }

    /* Erfolg: Sperre bleibt belegt, "fertig" vor dem Neustart melden */
    ESP_LOGI(TAG, "Update fertig, Neustart");
    anzeige("Update fertig – Neustart …");
    status("fertig", 100, "Update erfolgreich, Neustart …");
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
}

/* ------------------------------------------------------------------ Auftrag */

void fw_update_auftrag(const char *json)
{
    cJSON *j = cJSON_Parse(json);
    if (!j) {
        status("fehler", 0, "Auftrag ist kein gültiges JSON");
        return;
    }
    const cJSON *pfad = cJSON_GetObjectItem(j, "pfad");
    const cJSON *port = cJSON_GetObjectItem(j, "port");
    const cJSON *version = cJSON_GetObjectItem(j, "version");
    const cJSON *groesse = cJSON_GetObjectItem(j, "groesse");
    const cJSON *sha = cJSON_GetObjectItem(j, "sha256");
    bool erzwingen = cJSON_IsTrue(cJSON_GetObjectItem(j, "erzwingen"));
    auftrag_t *a = NULL;
    const char *fehler = NULL;

    if (!update_belegen()) {
        fehler = "Update läuft bereits";
        goto ende_ohne_sperre;
    }
    if (!cJSON_IsString(pfad) || strncmp(pfad->valuestring, "/hook/", 6) != 0) {
        fehler = "Ungültiger Pfad";
        goto ende;
    }
    if (!cJSON_IsNumber(port) || port->valuedouble < 1 || port->valuedouble > 65535) {
        fehler = "Ungültiger Port";
        goto ende;
    }
    if (!cJSON_IsString(version) || !version->valuestring[0]) {
        fehler = "Version fehlt";
        goto ende;
    }
    if (!cJSON_IsNumber(groesse) || groesse->valuedouble < GROESSE_MIN || groesse->valuedouble > 8 * 1024 * 1024) {
        fehler = "Größe passt nicht";
        goto ende;
    }
    if (!erzwingen && strcmp(version->valuestring, esp_app_get_description()->version) == 0) {
        update_freigeben();
        status("fertig", 100, "Version läuft bereits");
        cJSON_Delete(j);
        return;
    }
    a = calloc(1, sizeof(*a));
    if (!a) {
        fehler = "Zu wenig Speicher";
        goto ende;
    }
    if (!cJSON_IsString(sha) || !hex_lesen(sha->valuestring, a->sha)) {
        fehler = "Prüfsumme fehlt";
        goto ende;
    }
    if (!bild_basis_url(a->url, sizeof(a->url), (int)port->valuedouble, pfad->valuestring)) {
        fehler = "Ungültiger Pfad";
        goto ende;
    }
    strlcpy(a->version, version->valuestring, sizeof(a->version));
    a->groesse = (int)groesse->valuedouble;
    const cJSON *teil = cJSON_GetObjectItem(j, "teil");
    a->teil = cJSON_IsNumber(teil) && teil->valuedouble >= 4096 ? (int)teil->valuedouble : 0;
    ESP_LOGI(TAG, "Auftrag: Version %s, %d Byte%s", a->version, a->groesse, erzwingen ? " (erzwungen)" : "");

    if (xTaskCreate(update_task, "fw_update", TASK_STACK, a, 3, NULL) != pdPASS) {
        fehler = "Zu wenig Speicher";
        goto ende;
    }
    cJSON_Delete(j);
    return;

ende:
    update_freigeben();
ende_ohne_sperre:
    free(a);
    cJSON_Delete(j);
    ESP_LOGE(TAG, "Auftrag abgelehnt: %s", fehler);
    status("fehler", 0, fehler);
}
