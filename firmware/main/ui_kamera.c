/*
 * ui_kamera.c – Kachel „kamera“ (docs/schnittstelle-kacheln-3.md, Abschnitt 5)
 *
 * Ablauf:
 *  - Je Kachel ein LVGL-Timer (1 s Takt). Ist die Kachel sichtbar, das Display
 *    wach, kein Vollbild offen und das Intervall um, geht ein Auftrag an den
 *    gemeinsamen Bild-Abruf (bild_abruf.c: HTTP-GET
 *    http://<MQTT-Server>:<port><pfad>&b=<w>&h=<h>, Hardware-JPEG -> RGB565 im
 *    PSRAM, Doppelpuffer). Das Ergebnis kommt unter Display-Lock zurück und
 *    wird per lv_image_set_src angezeigt.
 *  - Antippen öffnet ein Vollbild-Overlay auf lv_layer_top() (eigenes Ziel mit
 *    eigenen Puffern, Intervall „voll“); Tippen oder 60 s schließen es.
 *
 * Speicher/Lebensdauer:
 *  - ui_kamera_freigeben() gibt das Bild-Ziel frei (bild_ziel_freigeben: läuft
 *    gerade ein Auftrag, gibt die Abruf-Task es danach frei).
 *  - Löscht LVGL die Kachel vorher, setzt LV_EVENT_DELETE die Objektzeiger auf
 *    NULL, verwirft offene Ergebnisse und löscht den Timer;
 *    ui_kamera_freigeben() bleibt trotzdem nötig.
 *
 * „Display wach“ fragt ui_wach() aus ui.c ab (Ruhe-Sperre nicht aktiv).
 */
#include "ui_kamera.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "esp_log.h"
#include "bild_abruf.h"
#include "ui.h"
#include "schrift.h"

static const char *TAG = "kamera";

#define URL_MAX         256
#define VOLL_ZU_MS      60000

/* ------------------------------------------------------------------ Typen */

/* Ein Anzeigeziel: Kachelbild oder Vollbild */
typedef struct {
    bild_ziel_t *bz;           /* Puffer/Aufträge in bild_abruf.c */
    lv_obj_t    *img;          /* NULL = Objekt gelöscht/geschlossen, Ergebnis verwerfen */
    lv_obj_t    *fehler;       /* „Kamerasymbol + kein Bild“ */
    uint32_t     letzt;        /* lv_tick des letzten Auftrags */
    bool         hat_bild;
} anzeige_t;

typedef struct {
    lv_obj_t   *box;           /* unser Inhalt in der Kachel */
    lv_obj_t   *kachel;
    lv_timer_t *timer;
    anzeige_t   anz;
    char        basis[URL_MAX - 32];   /* http://host:port/pfad (ohne b/h) */
    bool        ok;            /* pfad vorhanden */
    int         intervall_s;
    int         voll_s;
} kamera_t;

/* ------------------------------------------------------------------ Modulzustand */

/* Vollbild (immer nur eines) */
static anzeige_t   s_ov_anz;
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

/* nur unter Display-Lock: Fehlerhinweis zeigen/ausblenden */
static void anzeige_fehler(anzeige_t *a, bool fehler)
{
    if (a->fehler) {
        if (fehler) lv_obj_remove_flag(a->fehler, LV_OBJ_FLAG_HIDDEN);
        else        lv_obj_add_flag(a->fehler, LV_OBJ_FLAG_HIDDEN);
    }
    if (a->img) {
        if (fehler) lv_obj_add_flag(a->img, LV_OBJ_FLAG_HIDDEN);
        else        lv_obj_remove_flag(a->img, LV_OBJ_FLAG_HIDDEN);
    }
}

/* Rückruf aus bild_abruf.c (unter Display-Lock) */
static void bild_fertig(void *nutzer, const lv_image_dsc_t *bild)
{
    anzeige_t *a = nutzer;
    if (!a || !a->img) return;
    if (bild) {
        lv_image_set_src(a->img, bild);
        a->hat_bild = true;
        anzeige_fehler(a, false);
    } else {
        anzeige_fehler(a, true);
    }
}

/* nur unter Display-Lock: Auftrag einstellen, falls keiner offen */
static void auftrag_stellen(anzeige_t *a, const char *basis, int w, int h)
{
    if (bild_auftrag(a->bz, basis, w, h)) {
        a->letzt = lv_tick_get();
    }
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
    s_ov_anz.img = NULL;
    s_ov_anz.fehler = NULL;
    bild_ziel_verwerfen(s_ov_anz.bz);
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
    if (!s_ov || !ui_wach()) return;
    if (s_ov_anz.hat_bild && lv_tick_elaps(s_ov_anz.letzt) < (uint32_t)s_ov_voll_s * 1000) return;
    auftrag_stellen(&s_ov_anz, s_ov_basis,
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
    if (!s_ov_anz.bz) {
        s_ov_anz.bz = bild_ziel_neu(bild_fertig, &s_ov_anz);   /* bleibt bestehen */
    }
    s_ov = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_ov);
    lv_obj_set_size(s_ov, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(s_ov, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_ov, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_ov, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_ov, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_ov, vollbild_klick, LV_EVENT_CLICKED, NULL);

    s_ov_anz.fehler = fehler_erstellen(s_ov, true);
    lv_obj_add_flag(s_ov_anz.fehler, LV_OBJ_FLAG_HIDDEN);
    s_ov_anz.img = bild_erstellen(s_ov);
    s_ov_anz.hat_bild = false;
    bild_ziel_verwerfen(s_ov_anz.bz);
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
    anzeige_t *a = &k->anz;
    if (!k->ok || !k->box || !a->bz || s_ov) return;
    if (lv_obj_get_screen(k->box) != lv_screen_active() || !lv_obj_is_visible(k->box)) return;
    if (!ui_wach()) return;
    if (a->hat_bild && lv_tick_elaps(a->letzt) < (uint32_t)k->intervall_s * 1000) return;
    /* nach Fehlern ebenfalls im Intervall erneut versuchen */
    if (!a->hat_bild && a->letzt && lv_tick_elaps(a->letzt) < (uint32_t)k->intervall_s * 1000) return;
    int32_t w = lv_obj_get_width(k->box), h = lv_obj_get_height(k->box);
    if (w <= 0 || h <= 0) return;
    auftrag_stellen(a, k->basis, w, h);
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
    k->anz.img = NULL;
    k->anz.fehler = NULL;
    bild_ziel_verwerfen(k->anz.bz);
    k->box = NULL;
}

void *ui_kamera_erzeugen(lv_obj_t *kachel, const cJSON *kachel_cfg)
{
    if (!kachel) return NULL;
    kamera_t *k = calloc(1, sizeof(*k));
    if (!k) return NULL;
    k->kachel = kachel;

    const cJSON *kc = cJSON_GetObjectItemCaseSensitive(kachel_cfg, "kamera");
    const cJSON *pfad = cJSON_GetObjectItemCaseSensitive(kc, "pfad");
    int port = zahl_cfg(kc, "port", 3777, 1, 65535);
    k->intervall_s = zahl_cfg(kc, "intervall", 10, 2, 300);
    k->voll_s = zahl_cfg(kc, "voll", 2, 1, 30);
    k->ok = bild_basis_url(k->basis, sizeof(k->basis), port,
                           cJSON_IsString(pfad) ? pfad->valuestring : NULL);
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

    anzeige_t *a = &k->anz;
    int32_t hoehe = lv_obj_get_height(kachel);
    a->fehler = fehler_erstellen(k->box, false);
    if (hoehe > 0 && hoehe < 140) {
        /* kleine Kachel: Symbol kleiner */
        lv_obj_set_style_text_font(lv_obj_get_child(a->fehler, 0), schrift_symbol(30), 0);
    }
    if (k->ok) {
        lv_obj_add_flag(a->fehler, LV_OBJ_FLAG_HIDDEN);   /* erst bei Fehler zeigen */
    }
    a->img = bild_erstellen(k->box);

    lv_obj_add_flag(kachel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(kachel, kachel_klick, LV_EVENT_CLICKED, k);

    if (k->ok) {
        a->bz = bild_ziel_neu(bild_fertig, a);
        if (a->bz) {
            k->timer = lv_timer_create(kachel_tick, 1000, k);
            lv_timer_ready(k->timer);
        }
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
    k->anz.img = NULL;
    k->anz.fehler = NULL;
    bild_ziel_freigeben(k->anz.bz);   /* Rückruf danach nie mehr */
    k->anz.bz = NULL;
    free(k);
}
