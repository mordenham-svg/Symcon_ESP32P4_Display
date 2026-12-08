/*
 * ui_wetter.c – Wetter-Kachel (docs/schnittstelle-kacheln-6.md Abschnitt 4)
 *
 * Anordnung nach den Kachelfeldern (b, h aus config), wie Werte-Kachel und Editor-Vorschau:
 *  - 1x1 ("kompakt"): grosses Symbol, darunter Temperatur gross, darunter Zustandstext klein
 *  - breiter als hoch (b > h): links "jetzt" (Symbol + Temperatur, Text, "gefühlt x°"),
 *    rechts bis zu "tage" Spalten (mind. 70 px je Spalte): Wochentag, Symbol, Max, Min (70 %),
 *    Regen % (blau, nur ab 10 %)
 *  - sonst (hoeher als breit, 2x2 und groesser): oben "jetzt" gross (Symbol + Temperatur, Text,
 *    gefühlt, Feuchte, Wind), darunter Tageszeilen (Wochentag, Symbol, Regen %, Min–Max)
 *  - Kacheltext als Ueberschrift, falls gesetzt
 *
 * Statisch: alle Objekte entstehen einmal beim Erzeugen (Groesse dann bekannt); ein Paket
 * setzt nur Label-Texte (nur bei Aenderung). Keine Timer, keine Eigenzeichnung.
 * Schriftgroessen nur aus den Stufen, die ui.c ohnehin nutzt (jede Groesse kostet Speicher);
 * die Auswahl rechnet mit geschaetzten Zeilenhoehen/Breiten, damit beim Suchen keine
 * zusaetzlichen Schriften entstehen.
 *
 * Lebensdauer wie ui_diagramm.c: Loescht LVGL die Wurzel (mit der Kachel), setzt
 * LV_EVENT_DELETE den Zeiger auf NULL; ui_wetter_freigeben() loescht die Wurzel,
 * falls sie noch lebt, und gibt danach den Speicher frei.
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "ui_wetter.h"
#include "schrift.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "ui_wetter";

#define TAGE_MAX     7
#define SPALTE_MIN   70          /* Mindestbreite einer Tagesspalte (px) */
#define LUECKE       4           /* Abstand zwischen Zeilen/Spalten */
#define FARBE_REGEN  0x60a5fa

/* Schriftstufen wie ui.c; Symbolstufen = Textstufen + Symbolgroessen aus ui.c */
static const int TEXT_STUFEN[] = {44, 40, 36, 32, 28, 24, 22, 20, 18, 16, 14};
static const int SYM_STUFEN[]  = {72, 60, 44, 40, 36, 32, 30, 28, 24, 22, 20, 18, 16, 14};
#define ANZ(a) ((int)(sizeof(a) / sizeof((a)[0])))

/* Font Awesome im Text (Montserrat hat Font Awesome als Rueckfall, siehe schrift.c) */
#define SYM_TROPFEN  "\xEF\x81\x83"   /* droplet U+F043 */
#define SYM_WIND     "\xEF\x9C\xAE"   /* wind    U+F72E */

typedef enum { ART_KOMPAKT, ART_BREIT, ART_HOCH } art_t;

typedef struct {
    lv_obj_t *wt, *sym, *max, *min, *rp;   /* hoch: max = "Min – Max", min = NULL */
} tag_lbl_t;

typedef struct {
    lv_obj_t *wurzel;        /* NULL, sobald LVGL die Objekte geloescht hat */
    art_t     art;
    lv_obj_t *sym, *temp, *txt, *gef, *extra;   /* gef/extra je nach Art NULL */
    int       n_tage;        /* angelegte Tagesspalten/-zeilen */
    tag_lbl_t tag[TAGE_MAX];
} wetter_t;

/* ------------------------------------------------------------------ Hilfen */

static int stufe(int px)
{
    for (int i = 0; i < ANZ(TEXT_STUFEN); i++) {
        if (TEXT_STUFEN[i] <= px) {
            return TEXT_STUFEN[i];
        }
    }
    return TEXT_STUFEN[ANZ(TEXT_STUFEN) - 1];
}

static int sym_stufe(int px)
{
    for (int i = 0; i < ANZ(SYM_STUFEN); i++) {
        if (SYM_STUFEN[i] <= px) {
            return SYM_STUFEN[i];
        }
    }
    return SYM_STUFEN[ANZ(SYM_STUFEN) - 1];
}

/* Schaetzwerte (Montserrat ca. 1,22 x px, Font Awesome ca. 1,0 x px) */
static int32_t lh_text(int px) { return px * 5 / 4; }
static int32_t lh_sym(int px)  { return px * 11 / 10; }

static const char *text_aus(const cJSON *o, const char *name)
{
    const cJSON *t = cJSON_GetObjectItem(o, name);
    return cJSON_IsString(t) ? t->valuestring : "";
}

static lv_obj_t *behaelter(lv_obj_t *eltern)
{
    lv_obj_t *o = lv_obj_create(eltern);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

/* einzeiliges Label mit fester Hoehe (Textwechsel aendert das Layout nicht), zu lang -> "..." */
static lv_obj_t *label(lv_obj_t *eltern, const lv_font_t *f, const char *t, lv_text_align_t ausr)
{
    lv_obj_t *l = lv_label_create(eltern);
    lv_obj_set_style_text_font(l, f, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_height(l, lv_font_get_line_height(f));
    lv_obj_set_style_text_align(l, ausr, 0);
    lv_label_set_text(l, t);
    return l;
}

static void setzen(lv_obj_t *l, const char *t)
{
    if (l && strcmp(lv_label_get_text(l), t) != 0) {
        lv_label_set_text(l, t);
    }
}

static bool zahl_aus(const cJSON *o, const char *name, float *v)
{
    const cJSON *z = cJSON_GetObjectItem(o, name);
    if (!cJSON_IsNumber(z)) {
        return false;
    }
    *v = (float)z->valuedouble;
    return true;
}

/* "4,3°" bzw. "-0,5°" */
static void grad1(char *b, size_t n, float v)
{
    int z = (int)lroundf(LV_CLAMP(-999.0f, v, 999.0f) * 10.0f);
    int a = abs(z);
    snprintf(b, n, "%s%d,%d°", z < 0 ? "-" : "", a / 10, a % 10);
}

/* "6°" (ganze Grad, ohne "-0") */
static void grad0(char *b, size_t n, float v)
{
    snprintf(b, n, "%d°", (int)lroundf(LV_CLAMP(-999.0f, v, 999.0f)));
}

/* Symbolname -> UTF-8, unbekannt/leer -> Ersatz */
static void symbol(char out[5], const char *name, const char *ersatz)
{
    if (!schrift_symbol_utf8(name, out) && !schrift_symbol_utf8(ersatz, out)) {
        out[0] = 0;
    }
}

/* Ueberschrift (Kacheltext), liefert die verbrauchte Hoehe */
static int32_t ueberschrift(lv_obj_t *wurzel, const cJSON *cfg, int32_t h)
{
    const char *t = text_aus(cfg, "text");
    if (!t[0]) {
        return 0;
    }
    const lv_font_t *f = schrift_text(stufe(LV_CLAMP(14, h / 8, 24)));
    lv_obj_t *l = label(wurzel, f, t, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_width(l, lv_pct(100));
    lv_obj_set_style_text_opa(l, LV_OPA_80, 0);
    return lv_font_get_line_height(f) + LUECKE;
}

/* Zeile Symbol + Temperatur nebeneinander */
static void sym_temp_zeile(wetter_t *w, lv_obj_t *eltern, int sp, int tp, lv_flex_align_t haupt)
{
    lv_obj_t *z = behaelter(eltern);
    lv_obj_set_size(z, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(z, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(z, haupt, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(z, tp / 3, 0);
    w->sym = label(z, schrift_symbol(sp), "", LV_TEXT_ALIGN_CENTER);
    lv_obj_set_width(w->sym, LV_SIZE_CONTENT);
    w->temp = label(z, schrift_text(tp), "", LV_TEXT_ALIGN_LEFT);
    lv_obj_set_width(w->temp, LV_SIZE_CONTENT);
}

/* ------------------------------------------------------------------ Anordnungen */

/* 1x1: Symbol, Temperatur, Zustandstext untereinander, mittig */
static void kompakt_aufbauen(wetter_t *w, lv_obj_t *r, int32_t b, int32_t h)
{
    lv_obj_t *k = behaelter(r);
    lv_obj_set_width(k, lv_pct(100));
    lv_obj_set_flex_grow(k, 1);
    lv_obj_set_flex_flow(k, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(k, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    int tp = TEXT_STUFEN[ANZ(TEXT_STUFEN) - 1];
    for (int i = 0; i < ANZ(TEXT_STUFEN); i++) {
        int t = TEXT_STUFEN[i], s = sym_stufe(t * 3 / 2), kp = stufe(t * 45 / 100);
        if (lh_sym(s) + lh_text(t) + lh_text(kp) + 2 * LUECKE <= h && t * 3 <= b && s <= b) {
            tp = t;
            break;
        }
    }
    w->sym = label(k, schrift_symbol(sym_stufe(tp * 3 / 2)), "", LV_TEXT_ALIGN_CENTER);
    lv_obj_set_width(w->sym, lv_pct(100));
    w->temp = label(k, schrift_text(tp), "", LV_TEXT_ALIGN_CENTER);
    lv_obj_set_width(w->temp, lv_pct(100));
    w->txt = label(k, schrift_text(stufe(tp * 45 / 100)), "", LV_TEXT_ALIGN_CENTER);
    lv_obj_set_width(w->txt, lv_pct(100));
    lv_obj_set_style_text_opa(w->txt, LV_OPA_80, 0);
}

/* breiter als hoch: links "jetzt", rechts Tagesspalten */
static void breit_aufbauen(wetter_t *w, lv_obj_t *r, int32_t b, int32_t h, int tage)
{
    lv_obj_t *z = behaelter(r);
    lv_obj_set_width(z, lv_pct(100));
    lv_obj_set_flex_grow(z, 1);
    lv_obj_set_flex_flow(z, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(z, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(z, 2 * LUECKE, 0);

    /* links etwa 40 %, rechts so viele Spalten wie passen */
    int32_t links_b = b * 40 / 100;
    int32_t rechts_b = b - links_b - 2 * LUECKE;
    int spalten = tage < (int)(rechts_b / SPALTE_MIN) ? tage : (int)(rechts_b / SPALTE_MIN);
    if (spalten <= 0) {
        spalten = 0;
        links_b = b;
    }

    /* links: Symbol + Temperatur, Text, "gefühlt x°" */
    lv_obj_t *l = behaelter(z);
    lv_obj_set_size(l, links_b, lv_pct(100));
    lv_obj_set_flex_flow(l, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(l, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    int tp = TEXT_STUFEN[ANZ(TEXT_STUFEN) - 1];
    for (int i = 0; i < ANZ(TEXT_STUFEN); i++) {
        int t = TEXT_STUFEN[i], s = sym_stufe(t * 6 / 5), kp = stufe(t / 2);
        int32_t zeile = LV_MAX(lh_sym(s), lh_text(t));
        if (zeile + 2 * lh_text(kp) + 2 * LUECKE <= h && s * 5 / 4 + t / 3 + t * 3 <= links_b) {
            tp = t;
            break;
        }
    }
    int kp = stufe(tp / 2);
    sym_temp_zeile(w, l, sym_stufe(tp * 6 / 5), tp, LV_FLEX_ALIGN_START);
    w->txt = label(l, schrift_text(kp), "", LV_TEXT_ALIGN_LEFT);
    lv_obj_set_width(w->txt, lv_pct(100));
    w->gef = label(l, schrift_text(kp), "", LV_TEXT_ALIGN_LEFT);
    lv_obj_set_width(w->gef, lv_pct(100));
    lv_obj_set_style_text_opa(w->gef, LV_OPA_70, 0);

    if (spalten == 0) {
        return;
    }
    /* rechts: je Tag Wochentag, Symbol, Max, Min, Regen % */
    int32_t sb = (rechts_b - (spalten - 1) * LUECKE) / spalten;
    int dp = TEXT_STUFEN[ANZ(TEXT_STUFEN) - 1];
    for (int i = 0; i < ANZ(TEXT_STUFEN); i++) {
        int t = TEXT_STUFEN[i];
        if (t > 28) {
            continue;
        }
        int s = sym_stufe(t * 5 / 4), rp = stufe(t * 4 / 5);
        if (3 * lh_text(t) + lh_text(rp) + lh_sym(s) + 4 * 2 <= h && t * 5 / 2 <= sb) {
            dp = t;
            break;
        }
    }
    const lv_font_t *fd = schrift_text(dp);
    const lv_font_t *fr = schrift_text(stufe(dp * 4 / 5));
    const lv_font_t *fs = schrift_symbol(sym_stufe(dp * 5 / 4));
    lv_obj_t *rechts = behaelter(z);
    lv_obj_set_height(rechts, lv_pct(100));
    lv_obj_set_flex_grow(rechts, 1);
    lv_obj_set_flex_flow(rechts, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(rechts, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(rechts, LUECKE, 0);
    for (int i = 0; i < spalten; i++) {
        lv_obj_t *sp = behaelter(rechts);
        lv_obj_set_height(sp, lv_pct(100));
        lv_obj_set_flex_grow(sp, 1);
        lv_obj_set_flex_flow(sp, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(sp, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        tag_lbl_t *t = &w->tag[i];
        t->wt = label(sp, fd, "", LV_TEXT_ALIGN_CENTER);
        t->sym = label(sp, fs, "", LV_TEXT_ALIGN_CENTER);
        t->max = label(sp, fd, "", LV_TEXT_ALIGN_CENTER);
        t->min = label(sp, fd, "", LV_TEXT_ALIGN_CENTER);
        lv_obj_set_style_text_opa(t->min, LV_OPA_70, 0);
        t->rp = label(sp, fr, "", LV_TEXT_ALIGN_CENTER);
        lv_obj_set_style_text_color(t->rp, lv_color_hex(FARBE_REGEN), 0);
        lv_obj_t *alle[] = {t->wt, t->sym, t->max, t->min, t->rp};
        for (int j = 0; j < ANZ(alle); j++) {
            lv_obj_set_width(alle[j], lv_pct(100));
        }
    }
    w->n_tage = spalten;
}

/* hoeher als breit / 2x2 und groesser: oben "jetzt" gross, darunter Tageszeilen */
static void hoch_aufbauen(wetter_t *w, lv_obj_t *r, int32_t b, int32_t h, int tage)
{
    /* "jetzt" bekommt hoechstens gut die Haelfte, ohne Tage alles */
    int32_t jetzt_h = tage > 0 ? h * 55 / 100 : h;
    int tp = TEXT_STUFEN[ANZ(TEXT_STUFEN) - 1];
    for (int i = 0; i < ANZ(TEXT_STUFEN); i++) {
        int t = TEXT_STUFEN[i], s = sym_stufe(t * 8 / 5), kp = stufe(t / 2);
        int32_t zeile = LV_MAX(lh_sym(s), lh_text(t));
        if (zeile + 3 * lh_text(kp) + 3 * LUECKE <= jetzt_h
            && s * 5 / 4 + t / 3 + t * 3 <= b && kp * 9 <= b) {
            tp = t;
            break;
        }
    }
    int sp = sym_stufe(tp * 8 / 5), kp = stufe(tp / 2);
    lv_obj_t *j = behaelter(r);
    lv_obj_set_size(j, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(j, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(j, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(j, LUECKE, 0);
    sym_temp_zeile(w, j, sp, tp, LV_FLEX_ALIGN_CENTER);
    const lv_font_t *fk = schrift_text(kp);
    w->txt = label(j, fk, "", LV_TEXT_ALIGN_CENTER);
    lv_obj_set_width(w->txt, lv_pct(100));
    w->gef = label(j, fk, "", LV_TEXT_ALIGN_CENTER);
    lv_obj_set_width(w->gef, lv_pct(100));
    lv_obj_set_style_text_opa(w->gef, LV_OPA_70, 0);
    w->extra = label(j, fk, "", LV_TEXT_ALIGN_CENTER);
    lv_obj_set_width(w->extra, lv_pct(100));
    lv_obj_set_style_text_opa(w->extra, LV_OPA_70, 0);

    if (tage <= 0) {
        return;
    }
    /* tatsaechliche Hoehe von "jetzt" (Schriften sind jetzt angelegt) */
    int32_t belegt = LV_MAX(lv_font_get_line_height(schrift_symbol(sp)),
                            lv_font_get_line_height(schrift_text(tp)))
                   + 3 * lv_font_get_line_height(fk) + 4 * LUECKE;
    int32_t rest = h - belegt - 2 * LUECKE;

    /* Tageszeilen: groesste Stufe <= 28, bei der alle Tage passen; sonst so viele wie gehen */
    int dp = 0;
    for (int i = 0; i < ANZ(TEXT_STUFEN); i++) {
        int t = TEXT_STUFEN[i];
        if (t > 28) {
            continue;
        }
        int32_t zeile = LV_MAX(lh_text(t), lh_sym(sym_stufe(t * 11 / 10))) + 2;
        if (tage * zeile <= rest && t * 23 / 2 <= b) {
            dp = t;
            break;
        }
    }
    int zeilen = tage;
    if (!dp) {
        dp = TEXT_STUFEN[ANZ(TEXT_STUFEN) - 1];
        int32_t zeile = LV_MAX(lh_text(dp), lh_sym(sym_stufe(dp * 11 / 10))) + 2;
        zeilen = rest > 0 ? (int)(rest / zeile) : 0;
        zeilen = zeilen > tage ? tage : zeilen;
    }
    if (zeilen <= 0) {
        return;
    }
    int ds = sym_stufe(dp * 11 / 10);
    const lv_font_t *fd = schrift_text(dp);
    const lv_font_t *fs = schrift_symbol(ds);
    lv_obj_t *liste = behaelter(r);
    lv_obj_set_width(liste, lv_pct(100));
    lv_obj_set_flex_grow(liste, 1);
    lv_obj_set_flex_flow(liste, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(liste, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    for (int i = 0; i < zeilen; i++) {
        lv_obj_t *z = behaelter(liste);
        lv_obj_set_size(z, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(z, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(z, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(z, dp / 2, 0);
        tag_lbl_t *t = &w->tag[i];
        t->wt = label(z, fd, "", LV_TEXT_ALIGN_LEFT);
        lv_obj_set_width(t->wt, dp * 2);
        t->sym = label(z, fs, "", LV_TEXT_ALIGN_CENTER);
        lv_obj_set_width(t->sym, ds * 3 / 2);
        t->rp = label(z, fd, "", LV_TEXT_ALIGN_RIGHT);
        lv_obj_set_width(t->rp, dp * 3);
        lv_obj_set_style_text_color(t->rp, lv_color_hex(FARBE_REGEN), 0);
        t->max = label(z, fd, "", LV_TEXT_ALIGN_RIGHT);
        lv_obj_set_flex_grow(t->max, 1);
        t->min = NULL;
    }
    w->n_tage = zeilen;
}

/* ------------------------------------------------------------------ Paket */

static void tag_anzeigen(wetter_t *w, tag_lbl_t *t, const cJSON *d)
{
    char sym[5] = "", max[32] = "", min[32] = "", rp[32] = "", mm[80] = "";
    const char *wt = "";
    if (cJSON_IsObject(d)) {
        wt = text_aus(d, "wt");
        symbol(sym, text_aus(d, "sym"), "cloud");
        float v;
        if (zahl_aus(d, "max", &v)) {
            grad0(max, sizeof(max), v);
        }
        if (zahl_aus(d, "min", &v)) {
            grad0(min, sizeof(min), v);
        }
        if (zahl_aus(d, "rp", &v) && v >= 10.0f) {
            snprintf(rp, sizeof(rp), "%d %%", (int)lroundf(LV_MIN(v, 100.0f)));
        }
    }
    setzen(t->wt, wt);
    setzen(t->sym, sym);
    setzen(t->rp, rp);
    if (w->art == ART_HOCH) {
        /* eine Spalte "Min – Max" */
        if (min[0] || max[0]) {
            snprintf(mm, sizeof(mm), "%s – %s", min[0] ? min : "–", max[0] ? max : "–");
        }
        setzen(t->max, mm);
    } else {
        setzen(t->max, max);
        setzen(t->min, min);
    }
}

void ui_wetter_paket(void *h, const cJSON *paket)
{
    wetter_t *w = h;
    if (!w || !w->wurzel) {
        return;
    }
    const cJSON *j = cJSON_GetObjectItem(paket, "jetzt");   /* paket NULL -> NULL */
    char sym[5], temp[32] = "–", gef[48] = "", extra[96] = "";
    const char *txt = "";
    if (cJSON_IsObject(j)) {
        symbol(sym, text_aus(j, "sym"), "cloud");
        txt = text_aus(j, "txt");
        float v;
        if (zahl_aus(j, "t", &v)) {
            grad1(temp, sizeof(temp), v);
        }
        if (zahl_aus(j, "g", &v)) {
            char g[32];
            grad1(g, sizeof(g), v);
            snprintf(gef, sizeof(gef), "gefühlt %s", g);
        }
        float rh, wind;
        bool rh_da = zahl_aus(j, "rh", &rh), wind_da = zahl_aus(j, "wind", &wind);
        if (rh_da && wind_da) {
            snprintf(extra, sizeof(extra), SYM_TROPFEN " %d %%   " SYM_WIND " %d km/h",
                     (int)lroundf(rh), (int)lroundf(wind));
        } else if (rh_da) {
            snprintf(extra, sizeof(extra), SYM_TROPFEN " %d %%", (int)lroundf(rh));
        } else if (wind_da) {
            snprintf(extra, sizeof(extra), SYM_WIND " %d km/h", (int)lroundf(wind));
        }
    } else {
        symbol(sym, "cloud", "cloud");   /* noch keine Daten (jetzt: null) */
    }
    setzen(w->sym, sym);
    setzen(w->temp, temp);
    setzen(w->txt, txt);
    setzen(w->gef, gef);
    setzen(w->extra, extra);

    const cJSON *tage = cJSON_GetObjectItem(paket, "tage");
    for (int i = 0; i < w->n_tage; i++) {
        tag_anzeigen(w, &w->tag[i], cJSON_IsArray(tage) ? cJSON_GetArrayItem(tage, i) : NULL);
    }
}

/* ------------------------------------------------------------------ Lebensdauer */

static void wurzel_geloescht(lv_event_t *ev)
{
    wetter_t *w = lv_event_get_user_data(ev);
    w->wurzel = NULL;
}

void *ui_wetter_erzeugen(lv_obj_t *kachel, const cJSON *kachel_cfg)
{
    if (!kachel) {
        return NULL;
    }
    wetter_t *w = heap_caps_calloc(1, sizeof(wetter_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!w) {
        w = calloc(1, sizeof(wetter_t));
    }
    if (!w) {
        ESP_LOGE(TAG, "kein Speicher");
        return NULL;
    }

    /* Anordnung nach Kachelfeldern (wie Werte-Kachel und Editor-Vorschau) */
    const cJSON *bj = cJSON_GetObjectItem(kachel_cfg, "b");
    const cJSON *hj = cJSON_GetObjectItem(kachel_cfg, "h");
    int fb = cJSON_IsNumber(bj) ? bj->valueint : 1;
    int fh = cJSON_IsNumber(hj) ? hj->valueint : 1;
    w->art = (fb <= 1 && fh <= 1) ? ART_KOMPAKT : fb > fh ? ART_BREIT : ART_HOCH;

    const cJSON *tj = cJSON_GetObjectItem(cJSON_GetObjectItem(kachel_cfg, "wetter"), "tage");
    int tage = cJSON_IsNumber(tj) ? tj->valueint : 5;
    tage = LV_CLAMP(0, tage, TAGE_MAX);

    /* Wurzel: fuellt die Innenflaeche der Kachel; nicht anklickbar (Wischen geht durch) */
    lv_obj_t *r = behaelter(kachel);
    lv_obj_set_size(r, lv_pct(100), lv_pct(100));
    lv_obj_set_style_pad_hor(r, 8, 0);
    lv_obj_set_style_pad_ver(r, 4, 0);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(r, LUECKE, 0);
    w->wurzel = r;
    lv_obj_add_event_cb(r, wurzel_geloescht, LV_EVENT_DELETE, w);

    lv_obj_update_layout(r);
    int32_t b = lv_obj_get_content_width(r);
    int32_t h = lv_obj_get_content_height(r);
    h -= ueberschrift(r, kachel_cfg, h);

    switch (w->art) {
    case ART_KOMPAKT: kompakt_aufbauen(w, r, b, h);     break;
    case ART_BREIT:   breit_aufbauen(w, r, b, h, tage); break;
    case ART_HOCH:    hoch_aufbauen(w, r, b, h, tage);  break;
    }
    ui_wetter_paket(w, NULL);   /* bis zum ersten Paket: Symbol "cloud", "–" */
    return w;
}

void ui_wetter_freigeben(void *h)
{
    wetter_t *w = h;
    if (!w) {
        return;
    }
    if (w->wurzel) {
        lv_obj_delete(w->wurzel);   /* loest wurzel_geloescht aus */
    }
    heap_caps_free(w);
}
