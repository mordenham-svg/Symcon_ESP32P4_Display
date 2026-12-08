/*
 * ui_kamera.c – Kachel „kamera“ (docs/schnittstelle-kacheln-3.md, Abschnitt 5)
 *
 * Ablauf:
 *  - Je Kachel ein LVGL-Timer (1 s Takt). Ist die Kachel sichtbar, das Display
 *    wach, kein Vollbild offen und das Intervall um, geht ein Auftrag
 *    (fertige URL) in die Warteschlange.
 *  - EINE Hintergrund-Task arbeitet die Warteschlange ab (immer nur ein Abruf):
 *    HTTP-GET http://<MQTT-Server>:<port><pfad>&b=<w>&h=<h>, JPEG mit dem
 *    Hardware-Decoder nach RGB565 in den freien der zwei PSRAM-Puffer, dann
 *    unter Display-Lock lv_image_set_src + lv_image_cache_drop.
 *  - Antippen öffnet ein Vollbild-Overlay auf lv_layer_top() (eigenes Ziel mit
 *    eigenen Puffern, Intervall „voll“); Tippen oder 60 s schließen es.
 *
 * Speicher/Lebensdauer:
 *  - Alle Felder eines Ziels (Bild-Objekt, Puffer, Auftragsmerker) werden nur
 *    unter dem Display-Lock geändert. Die Task schreibt ohne Lock nur in den
 *    gerade NICHT angezeigten Puffer.
 *  - ui_kamera_freigeben() markiert das Kachel-Ziel als „tot“; läuft gerade ein
 *    Auftrag dafür, gibt die Task Puffer und Ziel danach frei, sonst sofort.
 *    Aufträge toter Ziele in der Warteschlange werden verworfen.
 *  - Löscht LVGL die Kachel vorher, setzt LV_EVENT_DELETE die Objektzeiger auf
 *    NULL und löscht den Timer; ui_kamera_freigeben() bleibt trotzdem nötig.
 *
 * „Display wach“ fragt ui_wach() aus ui.c ab (Ruhe-Sperre nicht aktiv).
 */
#include "ui_kamera.h"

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
#include "ui.h"
#include "zugang.h"
#include "schrift.h"
#include "misc/cache/instance/lv_image_cache.h"   /* lv_image_cache_drop */

static const char *TAG = "kamera";

#define URL_MAX         256
#define JPEG_MAX        (2 * 1024 * 1024)   /* größtes angenommenes JPEG */
#define JPEG_START      (128 * 1024)        /* Startgröße Eingangspuffer (ohne Content-Length) */
#define BILD_MAX_SEITE  1920                /* größte angenommene Bildkante (ohne GD im Modul) */
#define ANFRAGE_MAX     1280                /* b/h höchstens (Modul begrenzt ebenso) */
#define VOLL_ZU_MS      60000
#define HTTP_TIMEOUT_MS 8000
#define TASK_STACK      6144
#define WARTESCHLANGE   8

/* ------------------------------------------------------------------ Typen */

/* Ein Anzeigeziel: Kachelbild oder Vollbild, je mit Doppelpuffer */
typedef struct {
    lv_obj_t      *img;        /* NULL = Objekt gelöscht/geschlossen, Ergebnis verwerfen */
    lv_obj_t      *fehler;     /* „Kamerasymbol + kein Bild“ */
    lv_image_dsc_t dsc[2];
    uint8_t       *buf[2];
    size_t         cap[2];
    int            aktiv;      /* Index des angezeigten Puffers, -1 = noch keiner */
    bool           auftrag;    /* Auftrag in Warteschlange oder in Arbeit */
    bool           tot;        /* Besitzer freigegeben: nach Auftrag freigeben */
    bool           dynamisch;  /* mit malloc angelegt (Kachel), sonst statisch (Vollbild) */
    uint32_t       gen;        /* Ergebnis nur anzeigen, wenn gleich */
    uint32_t       letzt;      /* lv_tick des letzten Auftrags */
    bool           hat_bild;
} ziel_t;

typedef struct {
    ziel_t  *ziel;
    uint32_t gen;
    char     url[URL_MAX];
} auftrag_t;

typedef struct {
    lv_obj_t   *box;           /* unser Inhalt in der Kachel */
    lv_obj_t   *kachel;
    lv_timer_t *timer;
    ziel_t     *ziel;
    char        basis[URL_MAX - 32];   /* http://host:port/pfad (ohne b/h) */
    bool        ok;            /* pfad vorhanden */
    int         intervall_s;
    int         voll_s;
} kamera_t;

/* ------------------------------------------------------------------ Modulzustand */

static QueueHandle_t         s_q;
static jpeg_decoder_handle_t s_dec;
static uint8_t              *s_in;      /* Eingangspuffer (nur Task) */
static size_t                s_in_cap;

/* Vollbild (immer nur eines) */
static ziel_t      s_ov_ziel = { .aktiv = -1 };
static lv_obj_t   *s_ov;
static lv_timer_t *s_ov_tick, *s_ov_zu;
static kamera_t   *s_ov_besitzer;
static char        s_ov_basis[URL_MAX - 32];
static int         s_ov_voll_s;

/* ------------------------------------------------------------------ Hilfen */

static int zahl_cfg(const cJSON *o, const char *name, int standard, int min, int max)
{
    const cJSON *j = cJSON_GetObjectItemCaseSensitive(o, name);
    int v = cJSON_IsNumber(j) ? j->valueint : standard;
    if (v < min) v = min;
    if (v > max) v = max;
    return v;
}

static int auf16(int v)
{
    v = (v + 15) & ~15;
    if (v < 16) v = 16;
    if (v > ANFRAGE_MAX) v = ANFRAGE_MAX;
    return v;
}

static void ziel_puffer_frei(ziel_t *z)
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
static void ziel_frei(ziel_t *z)
{
    ziel_puffer_frei(z);
    if (z->dynamisch) {
        free(z);
    }
}

/* nur unter Display-Lock: Fehlerhinweis zeigen/ausblenden */
static void ziel_fehler(ziel_t *z, bool fehler)
{
    if (z->fehler) {
        if (fehler) lv_obj_remove_flag(z->fehler, LV_OBJ_FLAG_HIDDEN);
        else        lv_obj_add_flag(z->fehler, LV_OBJ_FLAG_HIDDEN);
    }
    if (z->img) {
        if (fehler) lv_obj_add_flag(z->img, LV_OBJ_FLAG_HIDDEN);
        else        lv_obj_remove_flag(z->img, LV_OBJ_FLAG_HIDDEN);
    }
}

/* Siehe Kopfkommentar: sichtbare leere Vollfläche auf lv_layer_top() = Sperre */
static bool display_wach(void)
{
    return ui_wach();
}

/* nur unter Display-Lock: Auftrag einstellen, falls keiner offen */
static void auftrag_stellen(ziel_t *z, const char *basis, int w, int h)
{
    if (z->auftrag || !s_q) return;
    auftrag_t a = { .ziel = z, .gen = z->gen };
    snprintf(a.url, sizeof(a.url), "%s%cb=%d&h=%d", basis,
             strchr(basis, '?') ? '&' : '?', auf16(w), auf16(h));
    if (xQueueSend(s_q, &a, 0) == pdTRUE) {
        z->auftrag = true;
        z->letzt = lv_tick_get();
    }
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
static int dekodieren(ziel_t *z, int len, uint32_t *w, uint32_t *h, uint32_t *stride)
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

static void kamera_task(void *arg)
{
    (void)arg;
    auftrag_t a;
    for (;;) {
        if (xQueueReceive(s_q, &a, portMAX_DELAY) != pdTRUE) continue;
        ziel_t *z = a.ziel;

        /* verwerfen, wenn das Ziel nicht mehr gebraucht wird */
        while (!anzeige_sperren(1000)) { }
        bool weiter = !z->tot && z->img && z->gen == a.gen;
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
        } else if (z->img && z->gen == a.gen) {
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
                lv_image_set_src(z->img, d);
                z->aktiv = i;
                z->hat_bild = true;
                ziel_fehler(z, false);
            } else {
                ziel_fehler(z, true);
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
    if (xTaskCreate(kamera_task, "kamera", TASK_STACK, NULL, 3, NULL) != pdPASS) {
        vQueueDelete(s_q);
        s_q = NULL;
        return false;
    }
    return true;
}

/* ------------------------------------------------------------------ Fehleranzeige */

static lv_obj_t *fehler_erstellen(lv_obj_t *eltern, bool gross)
{
    lv_obj_t *f = lv_obj_create(eltern);
    lv_obj_remove_style_all(f);
    lv_obj_set_size(f, lv_pct(100), lv_pct(100));
    lv_obj_remove_flag(f, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(f, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(f, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(f, 6, 0);

    char sym[5];
    lv_obj_t *s = lv_label_create(f);
    lv_obj_set_style_text_font(s, schrift_symbol(gross ? 72 : 44), 0);
    lv_label_set_text(s, schrift_symbol_utf8("camera", sym) ? sym : "");
    lv_obj_set_style_text_color(s, lv_color_hex(0x9e9e9e), 0);

    lv_obj_t *t = lv_label_create(f);
    lv_obj_set_style_text_font(t, schrift_text(gross ? 40 : 22), 0);
    lv_label_set_text(t, "kein Bild");
    lv_obj_set_style_text_color(t, lv_color_hex(0x9e9e9e), 0);
    return f;
}

static lv_obj_t *bild_erstellen(lv_obj_t *eltern)
{
    lv_obj_t *img = lv_image_create(eltern);
    lv_obj_set_size(img, lv_pct(100), lv_pct(100));
    lv_obj_center(img);
    /* Modul liefert b x h (auf 16 aufgerundet) -> mittig, ohne Skalierung */
    lv_image_set_inner_align(img, LV_IMAGE_ALIGN_CENTER);
    lv_obj_remove_flag(img, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(img, LV_OBJ_FLAG_HIDDEN);
    return img;
}

/* ------------------------------------------------------------------ Vollbild */

static void vollbild_schliessen(void)
{
    if (s_ov_tick) { lv_timer_delete(s_ov_tick); s_ov_tick = NULL; }
    if (s_ov_zu)   { lv_timer_delete(s_ov_zu);   s_ov_zu = NULL; }
    s_ov_ziel.img = NULL;
    s_ov_ziel.fehler = NULL;
    s_ov_ziel.gen++;
    s_ov_besitzer = NULL;
    if (s_ov) {
        lv_obj_t *o = s_ov;
        s_ov = NULL;
        lv_obj_delete_async(o);   /* evtl. aus dem eigenen Klick-Event heraus */
    }
    /* Puffer bleiben für das nächste Öffnen erhalten (ein Vollbild-Ziel) */
}

static void vollbild_tick(lv_timer_t *t)
{
    (void)t;
    if (!s_ov || !display_wach()) return;
    if (s_ov_ziel.hat_bild && lv_tick_elaps(s_ov_ziel.letzt) < (uint32_t)s_ov_voll_s * 1000) return;
    auftrag_stellen(&s_ov_ziel, s_ov_basis,
                    lv_display_get_horizontal_resolution(NULL),
                    lv_display_get_vertical_resolution(NULL));
}

static void vollbild_zu_timer(lv_timer_t *t)
{
    (void)t;
    s_ov_zu = NULL;               /* einmaliger Timer löscht sich selbst */
    vollbild_schliessen();
}

static void vollbild_klick(lv_event_t *e)
{
    (void)e;
    vollbild_schliessen();
}

static void vollbild_oeffnen(kamera_t *k)
{
    vollbild_schliessen();
    s_ov = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_ov);
    lv_obj_set_size(s_ov, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(s_ov, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_ov, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_ov, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_ov, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_ov, vollbild_klick, LV_EVENT_CLICKED, NULL);

    s_ov_ziel.fehler = fehler_erstellen(s_ov, true);
    lv_obj_add_flag(s_ov_ziel.fehler, LV_OBJ_FLAG_HIDDEN);
    s_ov_ziel.img = bild_erstellen(s_ov);
    s_ov_ziel.hat_bild = false;
    s_ov_ziel.gen++;
    s_ov_besitzer = k;
    strlcpy(s_ov_basis, k->basis, sizeof(s_ov_basis));
    s_ov_voll_s = k->voll_s;

    s_ov_tick = lv_timer_create(vollbild_tick, 500, NULL);
    s_ov_zu = lv_timer_create(vollbild_zu_timer, VOLL_ZU_MS, NULL);
    lv_timer_set_repeat_count(s_ov_zu, 1);
    vollbild_tick(NULL);
}

/* ------------------------------------------------------------------ Kachel */

static void kachel_tick(lv_timer_t *t)
{
    kamera_t *k = lv_timer_get_user_data(t);
    ziel_t *z = k->ziel;
    if (!k->ok || !k->box || !z || s_ov) return;
    if (lv_obj_get_screen(k->box) != lv_screen_active() || !lv_obj_is_visible(k->box)) return;
    if (!display_wach()) return;
    if (z->hat_bild && lv_tick_elaps(z->letzt) < (uint32_t)k->intervall_s * 1000) return;
    /* nach Fehlern ebenfalls im Intervall erneut versuchen */
    if (!z->hat_bild && z->letzt && lv_tick_elaps(z->letzt) < (uint32_t)k->intervall_s * 1000) return;
    int32_t w = lv_obj_get_width(k->box), h = lv_obj_get_height(k->box);
    if (w <= 0 || h <= 0) return;
    auftrag_stellen(z, k->basis, w, h);
}

static void kachel_klick(lv_event_t *e)
{
    kamera_t *k = lv_event_get_user_data(e);
    if (k->ok) vollbild_oeffnen(k);
}

/* unsere Box wird gelöscht (durch freigeben oder weil LVGL die Kachel löscht) */
static void box_geloescht(lv_event_t *e)
{
    kamera_t *k = lv_event_get_user_data(e);
    if (k->kachel) {
        lv_obj_remove_event_cb_with_user_data(k->kachel, kachel_klick, k);
        k->kachel = NULL;
    }
    if (k->timer) {
        lv_timer_delete(k->timer);
        k->timer = NULL;
    }
    if (k->ziel) {
        k->ziel->img = NULL;
        k->ziel->fehler = NULL;
    }
    k->box = NULL;
}

void *ui_kamera_erzeugen(lv_obj_t *kachel, const cJSON *kachel_cfg)
{
    if (!kachel) return NULL;
    kamera_t *k = calloc(1, sizeof(*k));
    ziel_t *z = calloc(1, sizeof(*z));
    if (!k || !z) {
        free(k);
        free(z);
        return NULL;
    }
    z->aktiv = -1;
    z->dynamisch = true;
    k->ziel = z;
    k->kachel = kachel;

    const cJSON *kc = cJSON_GetObjectItemCaseSensitive(kachel_cfg, "kamera");
    const cJSON *pfad = cJSON_GetObjectItemCaseSensitive(kc, "pfad");
    int port = zahl_cfg(kc, "port", 3777, 1, 65535);
    k->intervall_s = zahl_cfg(kc, "intervall", 10, 2, 300);
    k->voll_s = zahl_cfg(kc, "voll", 2, 1, 30);
    if (cJSON_IsString(pfad) && pfad->valuestring[0] && g_zugang.server[0]) {
        int n = snprintf(k->basis, sizeof(k->basis), "http://%s:%d%s%s", g_zugang.server, port,
                         pfad->valuestring[0] == '/' ? "" : "/", pfad->valuestring);
        k->ok = n > 0 && n < (int)sizeof(k->basis);
    }
    if (!k->ok) {
        ESP_LOGW(TAG, "Kamera-Kachel ohne gültigen Pfad/Server");
    }

    k->box = lv_obj_create(kachel);
    lv_obj_remove_style_all(k->box);
    lv_obj_set_size(k->box, lv_pct(100), lv_pct(100));
    lv_obj_center(k->box);
    lv_obj_remove_flag(k->box, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_clip_corner(k->box, true, 0);
    lv_obj_set_style_radius(k->box, lv_obj_get_style_radius(kachel, LV_PART_MAIN), 0);
    lv_obj_add_event_cb(k->box, box_geloescht, LV_EVENT_DELETE, k);

    int32_t hoehe = lv_obj_get_height(kachel);
    z->fehler = fehler_erstellen(k->box, false);
    if (hoehe > 0 && hoehe < 140) {
        /* kleine Kachel: Symbol kleiner */
        lv_obj_set_style_text_font(lv_obj_get_child(z->fehler, 0), schrift_symbol(30), 0);
    }
    if (k->ok) {
        lv_obj_add_flag(z->fehler, LV_OBJ_FLAG_HIDDEN);   /* erst bei Fehler zeigen */
    }
    z->img = bild_erstellen(k->box);

    lv_obj_add_flag(kachel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(kachel, kachel_klick, LV_EVENT_CLICKED, k);

    if (k->ok && task_starten()) {
        k->timer = lv_timer_create(kachel_tick, 1000, k);
        lv_timer_ready(k->timer);
    }
    return k;
}

void ui_kamera_freigeben(void *h)
{
    kamera_t *k = h;
    if (!k) return;
    if (s_ov_besitzer == k) {
        vollbild_schliessen();
    }
    if (k->box) {
        lv_obj_delete(k->box);     /* -> box_geloescht: Timer, Klick-Callback, Objektzeiger */
    }
    if (k->timer) {
        lv_timer_delete(k->timer);
        k->timer = NULL;
    }
    ziel_t *z = k->ziel;
    if (z) {
        z->tot = true;
        z->img = NULL;
        z->fehler = NULL;
        if (!z->auftrag) {
            ziel_frei(z);          /* sonst gibt die Task es nach dem Auftrag frei */
        }
    }
    free(k);
}
