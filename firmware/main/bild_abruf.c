/*
 * bild_abruf.c – HTTP-Abruf + Hardware-JPEG-Dekodierung (aus ui_kamera.c
 * ausgelagert, gemeinsam für Kamera und Spotify-Cover)
 *
 * Speicher/Lebensdauer:
 *  - Alle Felder eines Ziels werden nur unter dem Display-Lock geändert. Die
 *    Task schreibt ohne Lock nur in den gerade NICHT angezeigten Puffer.
 *  - bild_ziel_freigeben() markiert das Ziel als „tot“; läuft gerade ein
 *    Auftrag dafür, gibt die Task Puffer und Ziel danach frei, sonst sofort.
 *    Aufträge toter oder verworfener Ziele werden übersprungen.
 *  - Bildpuffer liegen im PSRAM (jpeg_alloc_decoder_mem), der Eingangspuffer
 *    wird für alle Aufträge gemeinsam genutzt.
 */
#include "bild_abruf.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "driver/jpeg_decode.h"
#include "anzeige_lock.h"
#include "zugang.h"
#include "misc/cache/instance/lv_image_cache.h"   /* lv_image_cache_drop */

static const char *TAG = "bild";

#define URL_MAX         256
#define JPEG_MAX        (2 * 1024 * 1024)   /* größtes angenommenes JPEG */
#define JPEG_START      (128 * 1024)        /* Startgröße Eingangspuffer (ohne Content-Length) */
#define BILD_MAX_SEITE  1920                /* größte angenommene Bildkante (ohne GD im Modul) */
#define ANFRAGE_MAX     1280                /* b/h höchstens (Modul begrenzt ebenso) */
#define HTTP_TIMEOUT_MS 8000
#define TASK_STACK      6144
#define WARTESCHLANGE   8

struct bild_ziel {
    bild_fertig_t  fertig;
    void          *nutzer;
    lv_image_dsc_t dsc[2];
    uint8_t       *buf[2];
    size_t         cap[2];
    int            aktiv;      /* Index des zuletzt gelieferten Puffers, -1 = keiner */
    bool           auftrag;    /* Auftrag in Warteschlange oder in Arbeit */
    bool           tot;        /* freigegeben: nach Auftrag freigeben */
    uint32_t       gen;        /* Ergebnis nur liefern, wenn gleich */
};

typedef struct {
    bild_ziel_t *ziel;
    uint32_t     gen;
    char         url[URL_MAX];
} auftrag_t;

static QueueHandle_t         s_q;
static jpeg_decoder_handle_t s_dec;
static uint8_t              *s_in;      /* Eingangspuffer (nur Task) */
static size_t                s_in_cap;

/* ------------------------------------------------------------------ Hilfen */

static int auf16(int v)
{
    v = (v + 15) & ~15;
    if (v < 16) v = 16;
    if (v > ANFRAGE_MAX) v = ANFRAGE_MAX;
    return v;
}

static void puffer_frei(bild_ziel_t *z)
{
    for (int i = 0; i < 2; i++) {
        if (z->buf[i]) {
            lv_image_cache_drop(&z->dsc[i]);
            free(z->buf[i]);       /* jpeg_alloc_decoder_mem -> heap_caps_aligned_calloc */
            z->buf[i] = NULL;
            z->cap[i] = 0;
        }
    }
    z->aktiv = -1;
}

/* nur unter Display-Lock */
static void ziel_frei(bild_ziel_t *z)
{
    puffer_frei(z);
    free(z);
}

/* ------------------------------------------------------------------ Task */

static bool in_puffer(size_t noetig)
{
    if (noetig <= s_in_cap) return true;
    if (noetig > JPEG_MAX) return false;
    jpeg_decode_memory_alloc_cfg_t mc = { .buffer_direction = JPEG_DEC_ALLOC_INPUT_BUFFER };
    size_t neu_cap = 0;
    uint8_t *neu = jpeg_alloc_decoder_mem(noetig, &mc, &neu_cap);
    if (!neu) return false;
    if (s_in) {
        memcpy(neu, s_in, s_in_cap);
        free(s_in);
    }
    s_in = neu;
    s_in_cap = neu_cap;
    return true;
}

/* Lädt das JPEG nach s_in; liefert Länge oder -1 */
static int holen(const char *url)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .buffer_size = 4096,
        .keep_alive_enable = false,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) return -1;
    int len = -1;
    if (esp_http_client_open(c, 0) != ESP_OK) {
        ESP_LOGW(TAG, "Verbindung fehlgeschlagen");
        goto ende;
    }
    int64_t cl = esp_http_client_fetch_headers(c);
    int status = esp_http_client_get_status_code(c);
    if (status != 200) {
        ESP_LOGW(TAG, "HTTP %d", status);
        goto ende;
    }
    if (cl > JPEG_MAX) {
        ESP_LOGW(TAG, "Bild zu groß (%lld Byte)", (long long)cl);
        goto ende;
    }
    if (!in_puffer(cl > 0 ? (size_t)cl : JPEG_START)) goto ende;
    size_t n = 0;
    for (;;) {
        if (n == s_in_cap) {
            if (cl > 0 || !in_puffer(s_in_cap * 2)) {
                if (cl <= 0) ESP_LOGW(TAG, "Bild zu groß");
                break;
            }
        }
        int r = esp_http_client_read(c, (char *)s_in + n, (int)(s_in_cap - n));
        if (r < 0) {
            ESP_LOGW(TAG, "Lesefehler");
            goto ende;
        }
        if (r == 0) break;
        n += (size_t)r;
        if (cl > 0 && n >= (size_t)cl) break;
    }
    if (cl > 0 && n != (size_t)cl) {
        ESP_LOGW(TAG, "unvollständig (%u von %lld)", (unsigned)n, (long long)cl);
        goto ende;
    }
    len = (int)n;
ende:
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
    return len;
}

/* Dekodiert s_in in den freien Puffer von z. Liefert Index oder -1.
 * Ohne Lock: der freie Puffer wird von LVGL nicht benutzt, und Puffer werden
 * nur freigegeben, wenn kein Auftrag läuft. */
static int dekodieren(bild_ziel_t *z, int len, uint32_t *w, uint32_t *h, uint32_t *stride)
{
    if (!s_dec) {
        jpeg_decode_engine_cfg_t ec = { .intr_priority = 0, .timeout_ms = 500 };
        if (jpeg_new_decoder_engine(&ec, &s_dec) != ESP_OK) {
            ESP_LOGE(TAG, "JPEG-Decoder nicht verfügbar");
            s_dec = NULL;
            return -1;
        }
    }
    jpeg_decode_picture_info_t info;
    if (jpeg_decoder_get_info(s_in, (uint32_t)len, &info) != ESP_OK) {
        ESP_LOGW(TAG, "kein gültiges JPEG");
        return -1;
    }
    if (info.width == 0 || info.height == 0
        || info.width > BILD_MAX_SEITE || info.height > BILD_MAX_SEITE) {
        ESP_LOGW(TAG, "Bildgröße %lux%lu nicht unterstützt",
                 (unsigned long)info.width, (unsigned long)info.height);
        return -1;
    }
    /* Ausgabe ist auf MCU-Größe aufgerundet (444/Grau 8x8, 422 16x8, 420 16x16) */
    uint32_t mx = 8, my = 8;
    if (info.sample_method == JPEG_DOWN_SAMPLING_YUV422) { mx = 16; }
    else if (info.sample_method == JPEG_DOWN_SAMPLING_YUV420) { mx = 16; my = 16; }
    uint32_t pw = (info.width + mx - 1) / mx * mx;
    uint32_t ph = (info.height + my - 1) / my * my;
    size_t noetig = (size_t)pw * ph * 2;

    int i = (z->aktiv == 0) ? 1 : 0;
    if (z->cap[i] < noetig) {
        /* alter freier Puffer ist nicht angezeigt -> darf weg; Cache-Eintrag
         * wird beim Anzeigen ohnehin verworfen */
        free(z->buf[i]);
        z->buf[i] = NULL;
        z->cap[i] = 0;
        jpeg_decode_memory_alloc_cfg_t mc = { .buffer_direction = JPEG_DEC_ALLOC_OUTPUT_BUFFER };
        size_t cap = 0;
        z->buf[i] = jpeg_alloc_decoder_mem(noetig, &mc, &cap);
        if (!z->buf[i]) {
            ESP_LOGE(TAG, "kein Speicher für %u Byte", (unsigned)noetig);
            return -1;
        }
        z->cap[i] = cap;
    }
    jpeg_decode_cfg_t dc = {
        .output_format = JPEG_DECODE_OUT_FORMAT_RGB565,
        .rgb_order = JPEG_DEC_RGB_ELEMENT_ORDER_BGR,   /* = Little Endian wie LVGL RGB565 */
        .conv_std = JPEG_YUV_RGB_CONV_STD_BT601,
    };
    uint32_t aus = 0;
    if (jpeg_decoder_process(s_dec, &dc, s_in, (uint32_t)len, z->buf[i], (uint32_t)z->cap[i], &aus) != ESP_OK) {
        ESP_LOGW(TAG, "Dekodieren fehlgeschlagen");
        return -1;
    }
    *w = info.width;
    *h = info.height;
    *stride = pw * 2;
    return i;
}

static void abruf_task(void *arg)
{
    (void)arg;
    auftrag_t a;
    for (;;) {
        if (xQueueReceive(s_q, &a, portMAX_DELAY) != pdTRUE) continue;
        bild_ziel_t *z = a.ziel;

        /* verwerfen, wenn das Ziel nicht mehr gebraucht wird */
        while (!anzeige_sperren(1000)) { }
        bool weiter = !z->tot && z->gen == a.gen;
        if (!weiter) {
            z->auftrag = false;
            if (z->tot) ziel_frei(z);
        }
        anzeige_freigeben();
        if (!weiter) continue;

        uint32_t w = 0, h = 0, stride = 0;
        int i = -1;
        int len = holen(a.url);
        if (len > 0) {
            i = dekodieren(z, len, &w, &h, &stride);
        }

        while (!anzeige_sperren(1000)) { }
        z->auftrag = false;
        if (z->tot) {
            ziel_frei(z);
        } else if (z->gen == a.gen) {
            if (i >= 0) {
                lv_image_dsc_t *d = &z->dsc[i];
                memset(d, 0, sizeof(*d));
                d->header.magic = LV_IMAGE_HEADER_MAGIC;
                d->header.cf = LV_COLOR_FORMAT_RGB565;
                d->header.w = w;
                d->header.h = h;
                d->header.stride = stride;
                d->data_size = stride * h;
                d->data = z->buf[i];
                lv_image_cache_drop(d);
                z->aktiv = i;
                if (z->fertig) z->fertig(z->nutzer, d);
            } else if (z->fertig) {
                z->fertig(z->nutzer, NULL);
            }
        }
        anzeige_freigeben();
    }
}

static bool task_starten(void)
{
    if (s_q) return true;
    s_q = xQueueCreate(WARTESCHLANGE, sizeof(auftrag_t));
    if (!s_q) return false;
    /* Stack intern (HTTP/lwIP), Bildpuffer liegen im PSRAM */
    if (xTaskCreate(abruf_task, "bild_abruf", TASK_STACK, NULL, 3, NULL) != pdPASS) {
        vQueueDelete(s_q);
        s_q = NULL;
        return false;
    }
    return true;
}

/* ------------------------------------------------------------------ Schnittstelle */

bild_ziel_t *bild_ziel_neu(bild_fertig_t fertig, void *nutzer)
{
    if (!task_starten()) return NULL;
    bild_ziel_t *z = calloc(1, sizeof(*z));
    if (!z) return NULL;
    z->fertig = fertig;
    z->nutzer = nutzer;
    z->aktiv = -1;
    return z;
}

bool bild_auftrag(bild_ziel_t *z, const char *basis, int b, int h)
{
    if (!z || z->tot || z->auftrag || !s_q || !basis || !basis[0]) return false;
    auftrag_t a = { .ziel = z, .gen = z->gen };
    snprintf(a.url, sizeof(a.url), "%s%cb=%d&h=%d", basis,
             strchr(basis, '?') ? '&' : '?', auf16(b), auf16(h));
    if (xQueueSend(s_q, &a, 0) != pdTRUE) return false;
    z->auftrag = true;
    return true;
}

bool bild_ziel_beschaeftigt(const bild_ziel_t *z)
{
    return z && z->auftrag;
}

void bild_ziel_verwerfen(bild_ziel_t *z)
{
    if (z) z->gen++;
}

void bild_ziel_leeren(bild_ziel_t *z)
{
    if (!z) return;
    z->gen++;
    if (!z->auftrag) {
        puffer_frei(z);
    }
}

void bild_ziel_freigeben(bild_ziel_t *z)
{
    if (!z) return;
    z->tot = true;
    z->fertig = NULL;
    z->nutzer = NULL;
    if (!z->auftrag) {
        ziel_frei(z);      /* sonst gibt die Task es nach dem Auftrag frei */
    }
}

bool bild_basis_url(char *out, size_t n, int port, const char *pfad)
{
    if (!out || n == 0) return false;
    out[0] = 0;
    if (!pfad || !pfad[0] || !g_zugang.server[0]) return false;
    int r = snprintf(out, n, "http://%s:%d%s%s", g_zugang.server, port,
                     pfad[0] == '/' ? "" : "/", pfad);
    if (r <= 0 || r >= (int)n) {
        out[0] = 0;
        return false;
    }
    return true;
}
