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
#include "einstellungen.h"
#include "mqtt_anbindung.h"
#include "lvgl.h"
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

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
    char text[40];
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
static lv_obj_t *s_status_lbl[MAX_SEITEN + 1];
static int       s_status_anzahl;
static lv_obj_t *s_warte_lbl;
static lv_obj_t *s_sperre;
static lv_obj_t *s_dialog;
static bool      s_konfiguriert;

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

/* Die eingebauten Montserrat-Schriften kennen nur ASCII: Umlaute und Sonderzeichen ersetzen.
 * (Spaeter: eigene Schrift mit Latin-1 einbinden.) */
static void text_anpassen(char *ziel, size_t n, const char *quelle)
{
    static const struct { const char *utf8; const char *ersatz; } tab[] = {
        {"\xC3\xA4", "ae"}, {"\xC3\xB6", "oe"}, {"\xC3\xBC", "ue"},
        {"\xC3\x84", "Ae"}, {"\xC3\x96", "Oe"}, {"\xC3\x9C", "Ue"},
        {"\xC3\x9F", "ss"}, {"\xC2\xB0", ""},   {"\xC2\xB5", "u"},
        {"\xE2\x82\xAC", "EUR"}, {"\xC2\xB2", "2"}, {"\xC2\xB3", "3"},
    };
    size_t o = 0;
    while (*quelle && o + 1 < n) {
        bool ersetzt = false;
        if ((unsigned char)*quelle >= 0x80) {
            for (size_t i = 0; i < sizeof(tab) / sizeof(tab[0]); i++) {
                size_t l = strlen(tab[i].utf8);
                if (strncmp(quelle, tab[i].utf8, l) == 0) {
                    for (const char *e = tab[i].ersatz; *e && o + 1 < n; e++) {
                        ziel[o++] = *e;
                    }
                    quelle += l;
                    ersetzt = true;
                    break;
                }
            }
            if (!ersetzt) {          /* unbekanntes Zeichen ueberspringen */
                quelle++;
                while (((unsigned char)*quelle & 0xC0) == 0x80) {
                    quelle++;
                }
                continue;
            }
        } else {
            ziel[o++] = *quelle++;
        }
    }
    ziel[o] = 0;
}

/* Symbolnamen aus Symcon (Font-Awesome- bzw. klassische Namen) auf die
 * eingebauten LVGL-Symbole abbilden. Teilstring-Vergleich, Gross/Klein egal. */
static const char *symbol_fuer(const char *name)
{
    static const struct { const char *teil; const char *sym; } tab[] = {
        {"bulb", LV_SYMBOL_POWER}, {"light", LV_SYMBOL_POWER}, {"lamp", LV_SYMBOL_POWER},
        {"power", LV_SYMBOL_POWER}, {"plug", LV_SYMBOL_POWER}, {"switch", LV_SYMBOL_POWER},
        {"drop", LV_SYMBOL_TINT}, {"humid", LV_SYMBOL_TINT}, {"water", LV_SYMBOL_TINT},
        {"tint", LV_SYMBOL_TINT}, {"music", LV_SYMBOL_AUDIO}, {"speaker", LV_SYMBOL_VOLUME_MAX},
        {"volume", LV_SYMBOL_VOLUME_MAX}, {"play", LV_SYMBOL_PLAY}, {"pause", LV_SYMBOL_PAUSE},
        {"stop", LV_SYMBOL_STOP}, {"shutter", LV_SYMBOL_DOWN}, {"blind", LV_SYMBOL_DOWN},
        {"down", LV_SYMBOL_DOWN}, {"up", LV_SYMBOL_UP}, {"home", LV_SYMBOL_HOME},
        {"house", LV_SYMBOL_HOME}, {"gear", LV_SYMBOL_SETTINGS}, {"setting", LV_SYMBOL_SETTINGS},
        {"alert", LV_SYMBOL_WARNING}, {"warn", LV_SYMBOL_WARNING}, {"alarm", LV_SYMBOL_WARNING},
        {"bell", LV_SYMBOL_BELL}, {"wifi", LV_SYMBOL_WIFI}, {"network", LV_SYMBOL_WIFI},
        {"battery", LV_SYMBOL_BATTERY_FULL}, {"bolt", LV_SYMBOL_CHARGE}, {"energy", LV_SYMBOL_CHARGE},
        {"electric", LV_SYMBOL_CHARGE}, {"flash", LV_SYMBOL_CHARGE}, {"motion", LV_SYMBOL_EYE_OPEN},
        {"presence", LV_SYMBOL_EYE_OPEN}, {"eye", LV_SYMBOL_EYE_OPEN}, {"mail", LV_SYMBOL_ENVELOPE},
        {"envelope", LV_SYMBOL_ENVELOPE}, {"refresh", LV_SYMBOL_REFRESH}, {"repeat", LV_SYMBOL_LOOP},
        {"camera", LV_SYMBOL_IMAGE}, {"image", LV_SYMBOL_IMAGE}, {"video", LV_SYMBOL_VIDEO},
        {"location", LV_SYMBOL_GPS}, {"gps", LV_SYMBOL_GPS}, {"check", LV_SYMBOL_OK},
        {"ok", LV_SYMBOL_OK}, {"close", LV_SYMBOL_CLOSE}, {"xmark", LV_SYMBOL_CLOSE},
        {"list", LV_SYMBOL_LIST}, {"menu", LV_SYMBOL_BARS}, {"bars", LV_SYMBOL_BARS},
        {"trash", LV_SYMBOL_TRASH}, {"phone", LV_SYMBOL_CALL}, {"usb", LV_SYMBOL_USB},
        {"bluetooth", LV_SYMBOL_BLUETOOTH}, {"plus", LV_SYMBOL_PLUS}, {"minus", LV_SYMBOL_MINUS},
    };
    if (!name || !name[0]) {
        return NULL;
    }
    char klein[48];
    size_t i = 0;
    for (; name[i] && i < sizeof(klein) - 1; i++) {
        klein[i] = (char)tolower((unsigned char)name[i]);
    }
    klein[i] = 0;
    for (size_t j = 0; j < sizeof(tab) / sizeof(tab[0]); j++) {
        if (strstr(klein, tab[j].teil)) {
            return tab[j].sym;
        }
    }
    return NULL;
}

typedef struct {
    const lv_font_t *icon, *wert, *text;
} schriften_t;

static schriften_t schriften_fuer(int spalten, int zeilen)
{
    int n = spalten > zeilen ? spalten : zeilen;
    if (n <= 3) return (schriften_t){&lv_font_montserrat_48, &lv_font_montserrat_40, &lv_font_montserrat_28};
    if (n <= 4) return (schriften_t){&lv_font_montserrat_40, &lv_font_montserrat_28, &lv_font_montserrat_20};
    if (n <= 6) return (schriften_t){&lv_font_montserrat_28, &lv_font_montserrat_20, &lv_font_montserrat_16};
    return (schriften_t){&lv_font_montserrat_20, &lv_font_montserrat_16, &lv_font_montserrat_12};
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

    lv_obj_t *p = lv_obj_create(s_dialog);
    lv_obj_set_size(p, 560, 1000);
    lv_obj_center(p);
    lv_obj_set_style_bg_color(p, lv_color_hex(FARBE_KACHEL), 0);
    lv_obj_set_style_border_width(p, 0, 0);
    lv_obj_set_style_radius(p, 36, 0);
    lv_obj_set_style_pad_all(p, 32, 0);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(p, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);

    char t[48];
    text_anpassen(t, sizeof(t), k->text);
    lv_obj_t *titel = lv_label_create(p);
    lv_label_set_text(titel, t);
    lv_obj_set_style_text_font(titel, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(titel, lv_color_hex(FARBE_TEXT_HELL), 0);

    lv_obj_t *wert = lv_label_create(p);
    lv_obj_set_style_text_font(wert, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(wert, lv_color_hex(FARBE_TEXT_HELL), 0);

    lv_obj_t *regler = lv_slider_create(p);
    lv_obj_set_size(regler, 120, 600);
    lv_slider_set_range(regler, (int32_t)k->min, (int32_t)k->max);
    int32_t akt = s_wert[id].gueltig ? (int32_t)s_wert[id].v : (int32_t)k->min;
    lv_slider_set_value(regler, akt, LV_ANIM_OFF);
    lv_label_set_text_fmt(wert, "%" LV_PRId32, akt);
    lv_obj_set_style_bg_color(regler, lv_color_hex(k->farbe_an), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(regler, lv_color_hex(FARBE_TEXT_HELL), LV_PART_KNOB);
    lv_obj_set_user_data(regler, wert);
    lv_obj_add_event_cb(regler, regler_event, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)id);
    lv_obj_add_event_cb(regler, regler_event, LV_EVENT_RELEASED, (void *)(intptr_t)id);

    lv_obj_t *ok = lv_button_create(p);
    lv_obj_set_size(ok, 240, 90);
    lv_obj_set_style_radius(ok, 24, 0);
    lv_obj_set_style_bg_color(ok, lv_color_hex(k->farbe_an), 0);
    lv_obj_add_event_cb(ok, dialog_ok_event, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ok_lbl = lv_label_create(ok);
    lv_label_set_text(ok_lbl, "OK");
    lv_obj_set_style_text_font(ok_lbl, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(ok_lbl, text_farbe_fuer(k->farbe_an), 0);
    lv_obj_center(ok_lbl);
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
    case KT_DIMMER:
        dialog_oeffnen(id);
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
    lv_obj_set_flex_align(o, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    if (k->typ != KT_ANZEIGE) {
        lv_obj_add_event_cb(o, kachel_event, LV_EVENT_CLICKED, (void *)(intptr_t)id);
    }

    const char *sym = symbol_fuer(text(kj, "icon"));
    if (sym) {
        k->icon_lbl = lv_label_create(o);
        lv_label_set_text(k->icon_lbl, sym);
        lv_obj_set_style_text_font(k->icon_lbl, f.icon, 0);
    }
    if (k->typ != KT_TASTER) {
        k->wert_lbl = lv_label_create(o);
        lv_obj_set_style_text_font(k->wert_lbl, f.wert, 0);
    }
    if (k->text[0]) {
        char t[48];
        text_anpassen(t, sizeof(t), k->text);
        k->text_lbl = lv_label_create(o);
        lv_label_set_text(k->text_lbl, t);
        lv_label_set_long_mode(k->text_lbl, LV_LABEL_LONG_DOT);
        lv_obj_set_width(k->text_lbl, lv_pct(100));
        lv_obj_set_style_text_align(k->text_lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(k->text_lbl, f.text, 0);
    }
    kachel_darstellen(id);
}

/* ------------------------------------------------------------------ Aufbau */

static lv_obj_t *statuszeile(lv_obj_t *eltern)
{
    lv_obj_t *l = lv_label_create(eltern);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(FARBE_TEXT_LEISE), 0);
    lv_label_set_text(l, "");
    if (s_status_anzahl < (int)(sizeof(s_status_lbl) / sizeof(s_status_lbl[0]))) {
        s_status_lbl[s_status_anzahl++] = l;
    }
    return l;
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
    lv_obj_set_style_bg_color(scr, lv_color_hex(FARBE_HINTERGRUND), 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_warte_lbl = lv_label_create(scr);
    lv_label_set_text(s_warte_lbl, "Warte auf Konfiguration\naus IP-Symcon ...");
    lv_obj_set_style_text_align(s_warte_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_warte_lbl, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(s_warte_lbl, lv_color_hex(FARBE_TEXT_HELL), 0);
    statuszeile(scr);

    sperre_erstellen();
}

void ui_konfig_uebernehmen(const char *json)
{
    cJSON *root = cJSON_Parse(json);
    if (!root) {
        ESP_LOGE(TAG, "Konfiguration ist kein gueltiges JSON");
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
    lv_obj_t *scr = lv_screen_active();
    lv_obj_clean(scr);
    s_warte_lbl = NULL;
    s_status_anzahl = 0;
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
        char name[48], titel[64];
        text_anpassen(name, sizeof(name), text(sj, "name"));
        if (anzahl > 1) {
            snprintf(titel, sizeof(titel), "%s  %d/%d", name, s + 1, anzahl);
        } else {
            strlcpy(titel, name, sizeof(titel));
        }
        lv_obj_t *tl = lv_label_create(kopf);
        lv_label_set_text(tl, titel);
        lv_obj_set_style_text_font(tl, &lv_font_montserrat_28, 0);
        lv_obj_set_style_text_color(tl, lv_color_hex(FARBE_TEXT_HELL), 0);
        statuszeile(kopf);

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

        schriften_t f = schriften_fuer(sp, ze);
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
    char s[64];
    if (!wlan) {
        snprintf(s, sizeof(s), LV_SYMBOL_WIFI " kein WLAN");
    } else if (!mqtt) {
        snprintf(s, sizeof(s), LV_SYMBOL_WIFI " Symcon nicht erreichbar");
    } else if (r->daten_ok && r->zustand != RADAR_KEIN_ZIEL) {
        snprintf(s, sizeof(s), "%s %d.%02d m", anwesend ? LV_SYMBOL_EYE_OPEN : LV_SYMBOL_EYE_CLOSE,
                 r->abstand_cm / 100, r->abstand_cm % 100);
    } else {
        s[0] = 0;
    }
    for (int i = 0; i < s_status_anzahl; i++) {
        lv_label_set_text(s_status_lbl[i], s);
    }
    (void)s_konfiguriert;
}

void ui_sperre(bool aktiv)
{
    if (aktiv) {
        dialog_schliessen();
        lv_obj_remove_flag(s_sperre, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_sperre, LV_OBJ_FLAG_HIDDEN);
    }
}
