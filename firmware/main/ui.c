/*
 * Oberflaeche, aufgebaut aus der Konfiguration des Symcon-Moduls.
 *
 *  - mehrere Seiten (Wischen), jede mit eigenem Raster 2x2 .. 8x8
 *  - Kacheltypen: schalter, anzeige, taster, dimmer
 *  - Kacheln koennen mehrere Zellen ueberspannen (b, h)
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include "ui.h"
#include "board.h"
#include "einstellungen.h"
#include "mqtt_anbindung.h"
#include "schrift.h"
#include "einrichtung.h"
#include "zeit.h"
#include <time.h>
#include "lvgl.h"
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "zugang.h"

static const char *TAG = "ui";

#define MAX_ID      512
#define MAX_SEITEN  16

#define FARBE_HINTERGRUND 0x101418
#define FARBE_KACHEL      0x2a3038
#define FARBE_AKTIV       0xf2b33d
#define FARBE_TEXT_HELL   0xe8eaed
#define FARBE_TEXT_DUNKEL 0x1a1a1a
#define FARBE_TEXT_LEISE  0x8a939e

typedef enum { KT_SCHALTER, KT_ANZEIGE, KT_TASTER, KT_DIMMER } kachel_typ_t;

typedef struct {
    lv_obj_t *obj;
    lv_obj_t *wert_lbl;
    lv_obj_t *text_lbl;
    lv_obj_t *icon_lbl;
    kachel_typ_t typ;
    uint32_t farbe, farbe_an;
    float min, max;
    int text_max;          /* groesste Schrift fuer die Beschriftung (px) */
    char sym[5], sym_an[5];/* Symbol normal / aktiv (UTF-8), leer = nicht gesetzt */
    char text[96];          /* bis 47 Zeichen UTF-8 (Editor-Grenze) */
} kachel_t;

typedef struct {
    char t[48];
    bool an;
    float v;
    bool gueltig;
} wert_t;

static kachel_t *s_k;          /* MAX_ID Eintraege, Index = Kachel-ID */
static wert_t   *s_wert;       /* letzter Wert je ID (kommt evtl. vor der Konfiguration) */
static int32_t  *s_dsc[MAX_SEITEN * 2];
/* Kopfzeile rechts: Temperatur, Uhrzeit, WLAN (eine je Seite + Wartebildschirm) */
typedef struct {
    lv_obj_t *temp, *zeit, *wlan;
} kopf_t;
static kopf_t    s_kopf[MAX_SEITEN + 1];
static int       s_kopf_anzahl;
static char      s_temp[48];          /* vom Symcon-Modul, "" = keine */
static char      s_zeit[8];           /* "HH:MM", "" = noch unbekannt */
static int       s_netz = -1;         /* 0 kein WLAN, 1 Symcon fehlt, 2 alles verbunden */
static lv_obj_t *s_warte_status;
static lv_obj_t *s_haupt;      /* Bildschirm mit den Seiten */
static lv_obj_t *s_warte_lbl;
static lv_obj_t *s_sperre;
static lv_obj_t *s_dialog;
static bool      s_konfiguriert;
static bool      s_neustart;   /* Ausrichtung geaendert, Neustart laeuft */

/* ------------------------------------------------------------------ Hilfen */

static uint32_t farbe_lesen(const cJSON *o, const char *name, uint32_t standard)
{
    const cJSON *f = cJSON_GetObjectItem(o, name);
    if (cJSON_IsString(f) && f->valuestring[0] == '#') {
        return (uint32_t)strtoul(f->valuestring + 1, NULL, 16);
    }
    return standard;
}

static int zahl(const cJSON *o, const char *name, int standard)
{
    const cJSON *z = cJSON_GetObjectItem(o, name);
    return cJSON_IsNumber(z) ? z->valueint : standard;
}

static float kommazahl(const cJSON *o, const char *name, float standard)
{
    const cJSON *z = cJSON_GetObjectItem(o, name);
    return cJSON_IsNumber(z) ? (float)z->valuedouble : standard;
}

static const char *text(const cJSON *o, const char *name)
{
    const cJSON *t = cJSON_GetObjectItem(o, name);
    return cJSON_IsString(t) ? t->valuestring : "";
}

static lv_color_t text_farbe_fuer(uint32_t hintergrund)
{
    uint32_t r = (hintergrund >> 16) & 0xff, g = (hintergrund >> 8) & 0xff, b = hintergrund & 0xff;
    return lv_color_hex((r * 299 + g * 587 + b * 114) / 1000 > 150 ? FARBE_TEXT_DUNKEL : FARBE_TEXT_HELL);
}

/* Montserrat (TTF) kann Umlaute, °, € usw. direkt darstellen */
static void text_anpassen(char *ziel, size_t n, const char *quelle)
{
    strlcpy(ziel, quelle, n);
}

typedef struct {
    const lv_font_t *icon, *wert;
    int text_max;          /* Beschriftung: groesste Schrift, wird bei langem Text kleiner */
} schriften_t;

static schriften_t schriften_fuer(int spalten, int zeilen)
{
    int n = spalten > zeilen ? spalten : zeilen;
    if (n <= 2) return (schriften_t){schrift_symbol(72), schrift_text(40), 44};
    if (n <= 3) return (schriften_t){schrift_symbol(60), schrift_text(32), 40};
    if (n <= 4) return (schriften_t){schrift_symbol(44), schrift_text(28), 32};
    if (n <= 6) return (schriften_t){schrift_symbol(30), schrift_text(22), 24};
    return (schriften_t){schrift_symbol(22), schrift_text(16), 20};
}

/*
 * Querformat: die Stufen oben sind fuer hochkant (bzw. quadratisch) abgestimmt.
 * Quer sind die Zellen bei gleicher Zeilenzahl deutlich niedriger; dann so weit
 * kleinere Stufen nehmen, bis Beschriftung, Symbol und Zustand uebereinander
 * in eine Zelle passen. Hochkant bleibt alles wie bisher.
 */
static schriften_t schriften_fuer_flaeche(int spalten, int zeilen)
{
    schriften_t f = schriften_fuer(spalten, zeilen);
    int32_t scr_b = lv_display_get_horizontal_resolution(NULL);
    int32_t scr_h = lv_display_get_vertical_resolution(NULL);
    if (scr_b <= scr_h) {
        return f;
    }
    /* Seite: 20 px Rand oben/unten, Kopfzeile ca. 70 px, Abstaende im Raster */
    int abstand = spalten > 5 || zeilen > 5 ? 8 : 16;
    int32_t zelle_h = (scr_h - 40 - 70 - (zeilen - 1) * abstand) / zeilen;
    static const int STUFEN_N[] = {2, 3, 4, 6, 8};
    int start = 0;
    while (start < 4 && STUFEN_N[start] < (spalten > zeilen ? spalten : zeilen)) {
        start++;
    }
    for (int i = start; i < 5; i++) {
        f = schriften_fuer(STUFEN_N[i], STUFEN_N[i]);
        /* Innenabstand 2 x 8, zwei Zeilenabstaende 4, Beschriftung einzeilig */
        int32_t bedarf = lv_font_get_line_height(f.icon) + lv_font_get_line_height(f.wert)
                       + lv_font_get_line_height(schrift_text(f.text_max)) + 16 + 8;
        if (bedarf <= zelle_h) {
            break;
        }
    }
    return f;
}

/* Schriftstufen fuer die Beschriftung (wenige feste Groessen: jede kostet Speicher) */
static const int TEXT_STUFEN[] = {44, 40, 36, 32, 28, 24, 22, 20, 18, 16, 14};

/*
 * Beschriftung so gross wie moeglich, aber passend zur Kachel:
 * erst einzeilig, bei Text mit Leerzeichen auch zweizeilig.
 */
static void text_einpassen(kachel_t *k)
{
    if (!k->text_lbl) {
        return;
    }
    const char *t = lv_label_get_text(k->text_lbl);
    int32_t b = lv_obj_get_content_width(k->obj);
    int32_t h = lv_obj_get_content_height(k->obj);
    if (b <= 0 || h <= 0) {
        return;
    }
    /* Platz, den Symbol und Zustand brauchen */
    int32_t abstand = lv_obj_get_style_pad_row(k->obj, 0);
    if (k->icon_lbl) {
        h -= lv_font_get_line_height(lv_obj_get_style_text_font(k->icon_lbl, 0)) + abstand;
    }
    if (k->wert_lbl) {
        h -= lv_font_get_line_height(lv_obj_get_style_text_font(k->wert_lbl, 0)) + abstand;
    }
    bool mehrere_woerter = strchr(t, ' ') != NULL;

    const lv_font_t *wahl = NULL;
    int anzahl = sizeof(TEXT_STUFEN) / sizeof(TEXT_STUFEN[0]);
    for (int i = 0; i < anzahl && !wahl; i++) {
        if (TEXT_STUFEN[i] > k->text_max) {
            continue;
        }
        const lv_font_t *f = schrift_text(TEXT_STUFEN[i]);
        int32_t zeile = lv_font_get_line_height(f);
        lv_point_t g;
        lv_text_get_size(&g, t, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (g.x <= b && zeile <= h) {
            wahl = f;   /* passt in eine Zeile */
        } else if (mehrere_woerter && 2 * zeile <= h) {
            lv_text_get_size(&g, t, f, 0, 0, b, LV_TEXT_FLAG_NONE);
            if (g.y <= 2 * zeile) {
                wahl = f;   /* passt in zwei Zeilen */
            }
        }
    }
    if (!wahl) {
        wahl = schrift_text(TEXT_STUFEN[anzahl - 1]);
    }
    if (lv_obj_get_style_text_font(k->text_lbl, 0) != wahl) {
        lv_obj_set_style_text_font(k->text_lbl, wahl, 0);
    }
}

static void kachel_groesse_event(lv_event_t *e)
{
    int id = (int)(intptr_t)lv_event_get_user_data(e);
    text_einpassen(&s_k[id]);
}

/* ------------------------------------------------------------------ Kacheln */

static void kachel_darstellen(int id)
{
    kachel_t *k = &s_k[id];
    if (!k->obj) {
        return;
    }
    const wert_t *w = &s_wert[id];
    bool aktiv = w->gueltig && w->an && (k->typ == KT_SCHALTER || k->typ == KT_DIMMER);
    uint32_t bg = aktiv ? k->farbe_an : k->farbe;
    lv_obj_set_style_bg_color(k->obj, lv_color_hex(bg), 0);
    lv_obj_set_style_text_color(k->obj, text_farbe_fuer(bg), 0);
    if (k->icon_lbl) {
        /* Symbol aktiv, wenn der Zustand "an" ist (z. B. Bool true) */
        bool an = w->gueltig && w->an;
        const char *sym = (an && k->sym_an[0]) ? k->sym_an : (k->sym[0] ? k->sym : k->sym_an);
        if (strcmp(lv_label_get_text(k->icon_lbl), sym) != 0) {
            lv_label_set_text(k->icon_lbl, sym);
        }
    }
    if (k->wert_lbl) {
        char t[64];
        text_anpassen(t, sizeof(t), w->gueltig ? w->t : "--");
        lv_label_set_text(k->wert_lbl, t);
    }
}

/* Dimmer-Dialog */
static void dialog_schliessen(void)
{
    if (s_dialog) {
        lv_obj_delete(s_dialog);
        s_dialog = NULL;
    }
}

static void dialog_ok_event(lv_event_t *e)
{
    (void)e;
    dialog_schliessen();
}

static void regler_event(lv_event_t *e)
{
    lv_obj_t *regler = lv_event_get_target(e);
    int id = (int)(intptr_t)lv_event_get_user_data(e);
    lv_obj_t *lbl = lv_obj_get_user_data(regler);
    int32_t v = lv_slider_get_value(regler);
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) {
        lv_label_set_text_fmt(lbl, "%" LV_PRId32, v);
    } else {
        char s[16];
        snprintf(s, sizeof(s), "%" LV_PRId32, v);
        mqtt_aktion(id, s);
    }
}

static void dialog_oeffnen(int id)
{
    kachel_t *k = &s_k[id];
    dialog_schliessen();

    s_dialog = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_dialog);
    lv_obj_set_size(s_dialog, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(s_dialog, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_dialog, LV_OPA_70, 0);
    lv_obj_add_flag(s_dialog, LV_OBJ_FLAG_CLICKABLE);

    /* Positionen aus der Bildschirmhoehe (5": 1280 -> Feld 1040 hoch,
     * 4B: 720 -> Feld 640 hoch): Titel, Wert, Regler, Abstand, OK */
    int32_t scr_h = lv_display_get_vertical_resolution(NULL);
    int32_t scr_b = lv_display_get_horizontal_resolution(NULL);
    bool gross = scr_h >= 1100;
    int32_t p_h = gross ? 1040 : scr_h - 80;
    int32_t p_b = scr_b - 120 < 600 ? scr_b - 120 : 600;
    int32_t wert_y = gross ? 86 : 72;
    int32_t regler_y = gross ? 190 : 160;
    int32_t ok_h = gross ? 140 : 100;
    int32_t ok_unten = gross ? 40 : 30;
    /* Abstand Regler -> OK: 110 px (5"), 50 px (4B); der Griff ragt etwas hinaus */
    int32_t regler_h = p_h - regler_y - ok_h - ok_unten - (gross ? 110 : 50);
    lv_obj_t *p = lv_obj_create(s_dialog);
    lv_obj_set_size(p, p_b, p_h);
    lv_obj_center(p);
    lv_obj_set_style_bg_color(p, lv_color_hex(FARBE_KACHEL), 0);
    lv_obj_set_style_border_width(p, 0, 0);
    lv_obj_set_style_radius(p, 36, 0);
    lv_obj_set_style_pad_all(p, 0, 0);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);

    char t[96];
    text_anpassen(t, sizeof(t), k->text);
    lv_obj_t *titel = lv_label_create(p);
    lv_label_set_text(titel, t);
    lv_label_set_long_mode(titel, LV_LABEL_LONG_DOT);
    lv_obj_set_width(titel, p_b - 60);
    lv_obj_set_style_text_align(titel, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(titel, schrift_text(32), 0);
    lv_obj_set_style_text_color(titel, lv_color_hex(FARBE_TEXT_HELL), 0);
    lv_obj_align(titel, LV_ALIGN_TOP_MID, 0, gross ? 32 : 24);

    lv_obj_t *wert = lv_label_create(p);
    lv_obj_set_style_text_font(wert, schrift_text(48), 0);
    lv_obj_set_style_text_color(wert, lv_color_hex(FARBE_TEXT_HELL), 0);
    lv_obj_align(wert, LV_ALIGN_TOP_MID, 0, wert_y);

    /* Regler (5": 190..750); der runde Griff ragt etwas ueber die Enden hinaus */
    lv_obj_t *regler = lv_slider_create(p);
    lv_obj_set_size(regler, gross ? 130 : 110, regler_h);
    lv_obj_align(regler, LV_ALIGN_TOP_MID, 0, regler_y);
    lv_slider_set_range(regler, (int32_t)k->min, (int32_t)k->max);
    int32_t akt = s_wert[id].gueltig ? (int32_t)s_wert[id].v : (int32_t)k->min;
    lv_slider_set_value(regler, akt, LV_ANIM_OFF);
    lv_label_set_text_fmt(wert, "%" LV_PRId32, akt);
    lv_obj_set_style_bg_color(regler, lv_color_hex(k->farbe_an), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(regler, lv_color_hex(FARBE_TEXT_HELL), LV_PART_KNOB);
    lv_obj_set_user_data(regler, wert);
    lv_obj_add_event_cb(regler, regler_event, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)id);
    lv_obj_add_event_cb(regler, regler_event, LV_EVENT_RELEASED, (void *)(intptr_t)id);

    /* OK (5": 860..1000, also gut 100 px unter dem Regler) */
    lv_obj_t *ok = lv_button_create(p);
    lv_obj_set_size(ok, p_b - 72, ok_h);
    lv_obj_align(ok, LV_ALIGN_BOTTOM_MID, 0, -ok_unten);
    lv_obj_set_style_radius(ok, 28, 0);
    lv_obj_set_style_shadow_width(ok, 0, 0);
    lv_obj_set_style_bg_color(ok, lv_color_hex(k->farbe_an), 0);
    lv_obj_add_event_cb(ok, dialog_ok_event, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ok_lbl = lv_label_create(ok);
    lv_label_set_text(ok_lbl, "OK");
    lv_obj_set_style_text_font(ok_lbl, schrift_text(48), 0);
    lv_obj_set_style_text_color(ok_lbl, text_farbe_fuer(k->farbe_an), 0);
    lv_obj_center(ok_lbl);
}

/* Dimmer: Einzelklick oeffnet den Regler erst, wenn kein zweiter Klick folgt.
 * Eigene Erkennung statt LV_EVENT_DOUBLE_CLICKED: LVGL verlangt, dass beide
 * Tipper hoechstens 10 px auseinander liegen - mit dem Finger kaum zu treffen. */
#define DOPPELKLICK_MS 450
static lv_timer_t *s_klick_timer;
static int         s_klick_id = -1;
static uint32_t    s_klick_zeit;

static void dimmer_einzelklick(lv_timer_t *t)
{
    int id = (int)(intptr_t)lv_timer_get_user_data(t);
    s_klick_timer = NULL;
    s_klick_id = -1;
    if (s_k[id].obj) {
        ESP_LOGI(TAG, "Dimmer %d: Regler", id);
        dialog_oeffnen(id);
    }
}

/* Doppelklick: an -> Minimum, aus -> Maximum */
static void dimmer_umschalten(int id)
{
    kachel_t *k = &s_k[id];
    wert_t *w = &s_wert[id];
    bool an = w->gueltig && w->v > k->min;
    float ziel = an ? k->min : k->max;
    ESP_LOGI(TAG, "Dimmer %d: Doppelklick -> %g", id, (double)ziel);
    char s[16];
    snprintf(s, sizeof(s), "%g", (double)ziel);
    mqtt_aktion(id, s);
    /* sofort anzeigen, Symcon bestaetigt mit dem neuen Wert */
    w->v = ziel;
    w->an = !an;
    w->gueltig = true;
    kachel_darstellen(id);
}

static void dimmer_event(lv_event_t *e)
{
    int id = (int)(intptr_t)lv_event_get_user_data(e);
    uint32_t jetzt = lv_tick_get();
    bool doppelt = s_klick_timer && s_klick_id == id && lv_tick_diff(jetzt, s_klick_zeit) <= DOPPELKLICK_MS;

    if (s_klick_timer) {
        lv_timer_delete(s_klick_timer);
        s_klick_timer = NULL;
    }
    if (doppelt) {
        s_klick_id = -1;
        dimmer_umschalten(id);
        return;
    }
    s_klick_id = id;
    s_klick_zeit = jetzt;
    s_klick_timer = lv_timer_create(dimmer_einzelklick, DOPPELKLICK_MS, (void *)(intptr_t)id);
    lv_timer_set_repeat_count(s_klick_timer, 1);
    lv_timer_set_auto_delete(s_klick_timer, true);
}

static void kachel_event(lv_event_t *e)
{
    int id = (int)(intptr_t)lv_event_get_user_data(e);
    kachel_t *k = &s_k[id];
    switch (k->typ) {
    case KT_SCHALTER:
        mqtt_aktion(id, "toggle");
        /* sofort umschalten, Symcon bestaetigt mit dem neuen Wert */
        s_wert[id].an = !s_wert[id].an;
        s_wert[id].gueltig = true;
        kachel_darstellen(id);
        break;
    case KT_TASTER:
        mqtt_aktion(id, "1");
        break;
    default:
        break;
    }
}

static void kachel_erstellen(lv_obj_t *raster, const cJSON *kj, schriften_t f)
{
    int id = zahl(kj, "id", -1);
    if (id < 0 || id >= MAX_ID) {
        return;
    }
    kachel_t *k = &s_k[id];
    memset(k, 0, sizeof(*k));

    const char *typ = text(kj, "typ");
    k->typ = strcmp(typ, "anzeige") == 0 ? KT_ANZEIGE
           : strcmp(typ, "taster") == 0  ? KT_TASTER
           : strcmp(typ, "dimmer") == 0  ? KT_DIMMER : KT_SCHALTER;
    k->farbe    = farbe_lesen(kj, "farbe", FARBE_KACHEL);
    k->farbe_an = farbe_lesen(kj, "farbe_an", FARBE_AKTIV);
    k->min      = kommazahl(kj, "min", 0);
    k->max      = kommazahl(kj, "max", 100);
    if (k->max <= k->min) {
        k->max = k->min + 100;
    }
    strlcpy(k->text, text(kj, "text"), sizeof(k->text));

    lv_obj_t *o = (k->typ == KT_ANZEIGE) ? lv_obj_create(raster) : lv_button_create(raster);
    k->obj = o;
    lv_obj_set_grid_cell(o, LV_GRID_ALIGN_STRETCH, zahl(kj, "x", 0), zahl(kj, "b", 1),
                            LV_GRID_ALIGN_STRETCH, zahl(kj, "y", 0), zahl(kj, "h", 1));
    lv_obj_set_style_radius(o, 28, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_shadow_width(o, 0, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(o, 8, 0);
    lv_obj_set_style_pad_row(o, 4, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(o, LV_FLEX_FLOW_COLUMN);
    /* von oben nach unten: Beschriftung, Symbol, Zustand */
    lv_obj_set_flex_align(o, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    if (k->typ == KT_DIMMER) {
        lv_obj_add_event_cb(o, dimmer_event, LV_EVENT_SHORT_CLICKED, (void *)(intptr_t)id);
    } else if (k->typ != KT_ANZEIGE) {
        lv_obj_add_event_cb(o, kachel_event, LV_EVENT_CLICKED, (void *)(intptr_t)id);
    }
    k->text_max = f.text_max;

    if (k->text[0]) {
        char t[96];
        text_anpassen(t, sizeof(t), k->text);
        k->text_lbl = lv_label_create(o);
        lv_label_set_text(k->text_lbl, t);
        lv_label_set_long_mode(k->text_lbl, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(k->text_lbl, lv_pct(100));
        lv_obj_set_style_text_align(k->text_lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(k->text_lbl, schrift_text(f.text_max), 0);
        /* endgueltige Groesse, sobald die Kachel ihre Masse kennt */
        lv_obj_add_event_cb(o, kachel_groesse_event, LV_EVENT_SIZE_CHANGED, (void *)(intptr_t)id);
    }
    if (!schrift_symbol_utf8(text(kj, "icon"), k->sym)) {
        k->sym[0] = 0;
    }
    if (!schrift_symbol_utf8(text(kj, "icon_an"), k->sym_an)) {
        k->sym_an[0] = 0;
    }
    if (k->sym[0] || k->sym_an[0]) {
        k->icon_lbl = lv_label_create(o);
        lv_label_set_text(k->icon_lbl, k->sym[0] ? k->sym : k->sym_an);
        lv_obj_set_style_text_font(k->icon_lbl, f.icon, 0);
    }
    if (k->typ != KT_TASTER) {
        k->wert_lbl = lv_label_create(o);
        lv_obj_set_style_text_font(k->wert_lbl, f.wert, 0);
    }
    kachel_darstellen(id);
}

/* ------------------------------------------------------------------ Aufbau */

/* Kopfzeile 3 s gedrueckt halten -> Einrichtung */
static void kopf_event(lv_event_t *e)
{
    static uint32_t start;
    static bool ausgeloest;
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        start = lv_tick_get();
        ausgeloest = false;
    } else if (code == LV_EVENT_PRESSING && !ausgeloest && lv_tick_elaps(start) > 3000) {
        ausgeloest = true;
        lv_indev_wait_release(lv_indev_active());
        einrichtung_oeffnen(true);
    }
}

static void einstellungen_event(lv_event_t *e)
{
    (void)e;
    einrichtung_oeffnen(true);
}

#define FARBE_WARNUNG 0xf2b33d
#define FARBE_FEHLER  0xff6b6b

static void kopf_temp_zeigen(const kopf_t *k)
{
    if (s_temp[0]) {
        char t[64], sym[5] = "";
        schrift_symbol_utf8("temperature-half", sym);
        snprintf(t, sizeof(t), "%s %s", sym, s_temp);
        lv_label_set_text(k->temp, t);
        lv_obj_remove_flag(k->temp, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(k->temp, LV_OBJ_FLAG_HIDDEN);
    }
}

static void kopf_zeit_zeigen(const kopf_t *k)
{
    lv_label_set_text(k->zeit, s_zeit);
    if (s_zeit[0]) {
        lv_obj_remove_flag(k->zeit, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(k->zeit, LV_OBJ_FLAG_HIDDEN);
    }
}

static void kopf_netz_zeigen(const kopf_t *k)
{
    /* weiss = verbunden, orange = WLAN ok aber Symcon fehlt, rot = kein WLAN */
    uint32_t f = s_netz == 2 ? FARBE_TEXT_HELL : s_netz == 1 ? FARBE_WARNUNG : FARBE_FEHLER;
    lv_obj_set_style_text_color(k->wlan, lv_color_hex(f), 0);
}

/* rechter Teil der Kopfzeile */
static lv_obj_t *kopf_info(lv_obj_t *eltern)
{
    lv_obj_t *z = lv_obj_create(eltern);
    lv_obj_remove_style_all(z);
    lv_obj_set_size(z, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(z, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(z, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(z, 24, 0);
    lv_obj_remove_flag(z, LV_OBJ_FLAG_CLICKABLE);

    if (s_kopf_anzahl >= (int)(sizeof(s_kopf) / sizeof(s_kopf[0]))) {
        return z;
    }
    kopf_t *k = &s_kopf[s_kopf_anzahl++];
    const lv_font_t *f = schrift_text(28);
    k->temp = lv_label_create(z);
    k->zeit = lv_label_create(z);
    k->wlan = lv_label_create(z);
    lv_obj_set_style_text_font(k->temp, f, 0);
    lv_obj_set_style_text_font(k->zeit, f, 0);
    lv_obj_set_style_text_font(k->wlan, f, 0);
    lv_obj_set_style_text_color(k->temp, lv_color_hex(FARBE_TEXT_HELL), 0);
    lv_obj_set_style_text_color(k->zeit, lv_color_hex(FARBE_TEXT_HELL), 0);
    lv_label_set_text(k->wlan, LV_SYMBOL_WIFI);
    kopf_temp_zeigen(k);
    kopf_zeit_zeigen(k);
    kopf_netz_zeigen(k);
    return z;
}

static void sperre_erstellen(void)
{
    s_sperre = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_sperre);
    lv_obj_set_size(s_sperre, lv_pct(100), lv_pct(100));
    lv_obj_add_flag(s_sperre, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_sperre, LV_OBJ_FLAG_HIDDEN);
}

void ui_erstellen(void)
{
    s_k = heap_caps_calloc(MAX_ID, sizeof(kachel_t), MALLOC_CAP_SPIRAM);
    s_wert = heap_caps_calloc(MAX_ID, sizeof(wert_t), MALLOC_CAP_SPIRAM);

    lv_obj_t *scr = lv_screen_active();
    s_haupt = scr;
    lv_obj_set_style_bg_color(scr, lv_color_hex(FARBE_HINTERGRUND), 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_warte_lbl = lv_label_create(scr);
    lv_label_set_text(s_warte_lbl, "Warte auf Konfiguration\naus IP-Symcon ...");
    lv_obj_set_style_text_align(s_warte_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_warte_lbl, schrift_text(28), 0);
    lv_obj_set_style_text_color(s_warte_lbl, lv_color_hex(FARBE_TEXT_HELL), 0);

    s_warte_status = lv_label_create(scr);
    lv_label_set_text(s_warte_status, "");
    lv_obj_set_style_text_font(s_warte_status, schrift_text(22), 0);
    lv_obj_set_style_text_color(s_warte_status, lv_color_hex(FARBE_TEXT_LEISE), 0);
    lv_obj_set_style_margin_top(s_warte_status, 20, 0);

    /* Uhr/WLAN oben rechts */
    lv_obj_t *info = kopf_info(scr);
    lv_obj_add_flag(info, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_align(info, LV_ALIGN_TOP_RIGHT, -20, 20);

    lv_obj_t *knopf = lv_button_create(scr);
    lv_obj_set_size(knopf, 360, 96);
    lv_obj_set_style_margin_top(knopf, 60, 0);
    lv_obj_set_style_radius(knopf, 18, 0);
    lv_obj_set_style_shadow_width(knopf, 0, 0);
    lv_obj_set_style_bg_color(knopf, lv_color_hex(FARBE_KACHEL), 0);
    lv_obj_add_event_cb(knopf, einstellungen_event, LV_EVENT_CLICKED, NULL);
    lv_obj_t *kl = lv_label_create(knopf);
    lv_label_set_text(kl, LV_SYMBOL_SETTINGS "  Einrichtung");
    lv_obj_set_style_text_font(kl, schrift_text(28), 0);
    lv_obj_set_style_text_color(kl, lv_color_hex(FARBE_TEXT_HELL), 0);
    lv_obj_center(kl);

    sperre_erstellen();
}

static void neustart_timer(lv_timer_t *t)
{
    (void)t;
    ESP_LOGI(TAG, "Neustart fuer neue Ausrichtung");
    esp_restart();
}

/*
 * Ausrichtung aus der Konfiguration. Der Adapter legt die Drehung (und die
 * gedrehten Bildpuffer) nur beim Start fest; eine Aenderung wird daher im NVS
 * gespeichert und das Display startet kontrolliert neu. Nach dem Neustart
 * meldet es sich per "hallo", Symcon schickt die Konfiguration erneut.
 * Liefert true, wenn neu gestartet wird (Oberflaeche dann nicht aufbauen).
 */
static bool ausrichtung_pruefen(const cJSON *root)
{
    if (s_neustart) {
        return true;
    }
    const cJSON *a = cJSON_GetObjectItem(root, "ausrichtung");
    if (!cJSON_IsString(a)) {
        const cJSON *disp = cJSON_GetObjectItem(root, "display");
        a = cJSON_IsObject(disp) ? cJSON_GetObjectItem(disp, "ausrichtung") : NULL;
    }
    if (!cJSON_IsString(a)) {
        return false;   /* aeltere Modulversion: Ausrichtung bleibt */
    }
    bool quer;
    if (strcmp(a->valuestring, "quer") == 0) {
        quer = true;
    } else if (strcmp(a->valuestring, "hoch") == 0) {
        quer = false;
    } else {
        ESP_LOGW(TAG, "unbekannte Ausrichtung '%s' ignoriert", a->valuestring);
        return false;
    }
    if (quer && BOARD_BREITE == BOARD_HOEHE) {
        ESP_LOGW(TAG, "Ausrichtung quer auf quadratischem Display (%s) ignoriert", BOARD_MODELL);
        return false;
    }
    if (quer == g_einst.quer) {
        return false;
    }
    ESP_LOGW(TAG, "Ausrichtung %s -> %s: speichern und neu starten",
             g_einst.quer ? "quer" : "hoch", quer ? "quer" : "hoch");
    if (!ausrichtung_speichern(quer)) {
        /* ohne Speichern kein Neustart, sonst entstuende eine Neustart-Schleife */
        ESP_LOGE(TAG, "Ausrichtung nicht gespeichert, bleibe bei %s", g_einst.quer ? "quer" : "hoch");
        return false;
    }
    s_neustart = true;
    dialog_schliessen();
    ui_meldung(quer ? "Ausrichtung wird auf quer umgestellt …" : "Ausrichtung wird auf hoch umgestellt …");
    lv_timer_t *t = lv_timer_create(neustart_timer, 1500, NULL);
    lv_timer_set_repeat_count(t, 1);
    return true;
}

void ui_konfig_uebernehmen(const char *json)
{
    cJSON *root = cJSON_Parse(json);
    if (!root) {
        ESP_LOGE(TAG, "Konfiguration ist kein gueltiges JSON");
        return;
    }

    /* "display": Modell, fuer das die Oberflaeche im Symcon-Modul geplant ist.
     * Nur Hinweis, die Oberflaeche wird trotzdem aufgebaut. */
    const cJSON *disp = cJSON_GetObjectItem(root, "display");
    if (cJSON_IsString(disp) && disp->valuestring[0] && strcmp(disp->valuestring, BOARD_MODELL) != 0) {
        ESP_LOGW(TAG, "Konfiguration ist fuer Display '%s', dieses ist '%s'", disp->valuestring, BOARD_MODELL);
    }

    /* "ausrichtung": "hoch" | "quer" (oben; zur Sicherheit auch in "display",
     * falls das ein Objekt ist). Aenderung -> speichern und neu starten. */
    if (ausrichtung_pruefen(root)) {
        cJSON_Delete(root);
        return;
    }

    const cJSON *anz = cJSON_GetObjectItem(root, "anzeige");
    if (anz) {
        g_einst.timeout_s = zahl(anz, "timeout", g_einst.timeout_s);
        g_einst.hell_an   = zahl(anz, "hell_an", g_einst.hell_an);
        g_einst.hell_ruhe = zahl(anz, "hell_ruhe", g_einst.hell_ruhe);
        g_einst.radar_cm  = zahl(anz, "radar_cm", g_einst.radar_cm);
    }

    /* alte Oberflaeche abbauen */
    dialog_schliessen();
    if (s_klick_timer) {
        lv_timer_delete(s_klick_timer);
        s_klick_timer = NULL;
    }
    s_klick_id = -1;
    lv_obj_t *scr = s_haupt;   /* nicht lv_screen_active(): evtl. ist die Einrichtung offen */
    lv_obj_clean(scr);
    s_warte_lbl = NULL;
    s_warte_status = NULL;
    s_kopf_anzahl = 0;
    for (int i = 0; i < MAX_ID; i++) {
        s_k[i].obj = NULL;
    }
    for (int i = 0; i < MAX_SEITEN * 2; i++) {
        free(s_dsc[i]);
        s_dsc[i] = NULL;
    }

    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_t *tv = lv_tileview_create(scr);
    lv_obj_set_size(tv, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(tv, lv_color_hex(FARBE_HINTERGRUND), 0);
    lv_obj_set_scrollbar_mode(tv, LV_SCROLLBAR_MODE_OFF);

    const cJSON *seiten = cJSON_GetObjectItem(root, "seiten");
    const cJSON *kacheln = cJSON_GetObjectItem(root, "kacheln");
    int anzahl = cJSON_GetArraySize(seiten);
    if (anzahl > MAX_SEITEN) {
        anzahl = MAX_SEITEN;
    }

    for (int s = 0; s < anzahl; s++) {
        const cJSON *sj = cJSON_GetArrayItem(seiten, s);
        int sp = zahl(sj, "spalten", 2), ze = zahl(sj, "zeilen", 3);
        sp = sp < 2 ? 2 : sp > 8 ? 8 : sp;
        ze = ze < 2 ? 2 : ze > 8 ? 8 : ze;

        lv_dir_t dir = (s > 0 ? LV_DIR_LEFT : 0) | (s < anzahl - 1 ? LV_DIR_RIGHT : 0);
        lv_obj_t *seite = lv_tileview_add_tile(tv, (uint8_t)s, 0, dir);
        lv_obj_set_style_pad_all(seite, 20, 0);
        lv_obj_set_style_pad_row(seite, 12, 0);
        lv_obj_set_flex_flow(seite, LV_FLEX_FLOW_COLUMN);

        /* Kopfzeile: Seitenname links, Status rechts */
        lv_obj_t *kopf = lv_obj_create(seite);
        lv_obj_remove_style_all(kopf);
        lv_obj_set_size(kopf, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(kopf, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(kopf, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_add_flag(kopf, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_pad_ver(kopf, 10, 0);
        lv_obj_add_event_cb(kopf, kopf_event, LV_EVENT_PRESSED, NULL);
        lv_obj_add_event_cb(kopf, kopf_event, LV_EVENT_PRESSING, NULL);
        char name[96], titel[112];
        text_anpassen(name, sizeof(name), text(sj, "name"));
        if (anzahl > 1) {
            snprintf(titel, sizeof(titel), "%s  %d/%d", name, s + 1, anzahl);
        } else {
            strlcpy(titel, name, sizeof(titel));
        }
        lv_obj_t *tl = lv_label_create(kopf);
        lv_label_set_text(tl, titel);
        lv_obj_set_style_text_font(tl, schrift_text(28), 0);
        lv_obj_set_style_text_color(tl, lv_color_hex(FARBE_TEXT_HELL), 0);
        lv_label_set_long_mode(tl, LV_LABEL_LONG_DOT);
        lv_obj_set_flex_grow(tl, 1);
        kopf_info(kopf);

        /* Raster */
        int32_t *spalten = calloc(sp + 1, sizeof(int32_t));
        int32_t *zeilen = calloc(ze + 1, sizeof(int32_t));
        for (int i = 0; i < sp; i++) spalten[i] = LV_GRID_FR(1);
        for (int i = 0; i < ze; i++) zeilen[i] = LV_GRID_FR(1);
        spalten[sp] = LV_GRID_TEMPLATE_LAST;
        zeilen[ze] = LV_GRID_TEMPLATE_LAST;
        s_dsc[s * 2] = spalten;
        s_dsc[s * 2 + 1] = zeilen;

        lv_obj_t *raster = lv_obj_create(seite);
        lv_obj_remove_style_all(raster);
        lv_obj_set_width(raster, lv_pct(100));
        lv_obj_set_flex_grow(raster, 1);
        int abstand = sp > 5 || ze > 5 ? 8 : 16;
        lv_obj_set_style_pad_column(raster, abstand, 0);
        lv_obj_set_style_pad_row(raster, abstand, 0);
        lv_obj_set_grid_dsc_array(raster, spalten, zeilen);
        lv_obj_remove_flag(raster, LV_OBJ_FLAG_SCROLLABLE);

        schriften_t f = schriften_fuer_flaeche(sp, ze);
        const cJSON *kj;
        cJSON_ArrayForEach(kj, kacheln) {
            if (zahl(kj, "s", 0) != s) {
                continue;
            }
            int x = zahl(kj, "x", 0), y = zahl(kj, "y", 0);
            if (x < 0 || y < 0 || x >= sp || y >= ze) {
                ESP_LOGW(TAG, "Kachel %d liegt ausserhalb des Rasters", zahl(kj, "id", -1));
                continue;
            }
            kachel_erstellen(raster, kj, f);
        }
    }

    if (anzahl == 0) {
        lv_obj_t *l = lv_label_create(tv);
        lv_label_set_text(l, "Keine Seiten konfiguriert");
        lv_obj_set_style_text_color(l, lv_color_hex(FARBE_TEXT_HELL), 0);
        lv_obj_center(l);
    }

    s_konfiguriert = true;
    cJSON_Delete(root);
    ESP_LOGI(TAG, "%d Seite(n) aufgebaut", anzahl);
}

void ui_wert_setzen(int id, const char *t, bool an, float wert)
{
    if (id < 0 || id >= MAX_ID || !s_wert) {
        return;
    }
    wert_t *w = &s_wert[id];
    strlcpy(w->t, t, sizeof(w->t));
    w->an = an;
    w->v = wert;
    w->gueltig = true;
    kachel_darstellen(id);
}

void ui_status_anzeigen(bool wlan, bool mqtt, const radar_daten_t *r, bool anwesend)
{
    (void)r;
    (void)anwesend;

    /* Verbindung */
    int netz = !wlan ? 0 : !mqtt ? 1 : 2;
    if (netz != s_netz) {
        s_netz = netz;
        for (int i = 0; i < s_kopf_anzahl; i++) {
            kopf_netz_zeigen(&s_kopf[i]);
        }
        if (s_warte_status) {
            lv_label_set_text(s_warte_status, netz == 0 ? "WLAN nicht verbunden"
                                            : netz == 1 ? "IP-Symcon (MQTT) nicht erreichbar" : "");
        }
    }

    /* Uhrzeit, nur bei Aenderung neu zeichnen */
    char z[8] = "";
    if (zeit_gueltig()) {
        time_t jetzt = time(NULL);
        struct tm t;
        localtime_r(&jetzt, &t);
        strftime(z, sizeof(z), "%H:%M", &t);
    }
    if (strcmp(z, s_zeit) != 0) {
        strlcpy(s_zeit, z, sizeof(s_zeit));
        for (int i = 0; i < s_kopf_anzahl; i++) {
            kopf_zeit_zeigen(&s_kopf[i]);
        }
    }
    (void)s_konfiguriert;
}

void ui_kopf_temperatur(const char *t)
{
    if (strcmp(t, s_temp) == 0) {
        return;
    }
    strlcpy(s_temp, t, sizeof(s_temp));
    for (int i = 0; i < s_kopf_anzahl; i++) {
        kopf_temp_zeigen(&s_kopf[i]);
    }
}

void ui_sperre(bool aktiv)
{
    if (aktiv) {
        dialog_schliessen();
        lv_obj_remove_flag(s_sperre, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_sperre);   /* auch ueber offenen Auswahllisten */
    } else {
        lv_obj_add_flag(s_sperre, LV_OBJ_FLAG_HIDDEN);
    }
}

lv_obj_t *ui_hauptbildschirm(void)
{
    return s_haupt;
}

/* ------------------------------------------------------------------ Meldung */

static lv_obj_t *s_meldung, *s_meldung_lbl;

void ui_meldung(const char *text)
{
    if (!text) {
        if (s_meldung) {
            lv_obj_add_flag(s_meldung, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }
    if (!s_meldung) {
        s_meldung = lv_obj_create(lv_layer_top());
        lv_obj_set_size(s_meldung, lv_pct(80), LV_SIZE_CONTENT);
        lv_obj_center(s_meldung);
        lv_obj_set_style_bg_color(s_meldung, lv_color_hex(0x2a3038), 0);
        lv_obj_set_style_border_width(s_meldung, 0, 0);
        lv_obj_set_style_radius(s_meldung, 24, 0);
        lv_obj_set_style_pad_all(s_meldung, 40, 0);
        lv_obj_remove_flag(s_meldung, LV_OBJ_FLAG_SCROLLABLE);
        s_meldung_lbl = lv_label_create(s_meldung);
        lv_obj_set_width(s_meldung_lbl, lv_pct(100));
        lv_label_set_long_mode(s_meldung_lbl, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(s_meldung_lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(s_meldung_lbl, schrift_text(40), 0);
        lv_obj_set_style_text_color(s_meldung_lbl, lv_color_hex(0xf2b33d), 0);
    }
    lv_label_set_text(s_meldung_lbl, text);
    lv_obj_remove_flag(s_meldung, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_meldung);
}
