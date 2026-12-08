/*
 * ui_heizung.c – Kachel „heizung“ (docs/schnittstelle-kacheln-7.md, Abschnitte 3.2–3.4)
 *
 * Grundsatz: Symcon rechnet und formatiert, das Display zeigt. Das Paket aus
 * <topic>/heizung/<id> bringt den Sollwert als Zahl (für den Regler) und die
 * fertigen Texte „st“ (Soll) und „it“ (Ist).
 *
 * Layout (einmal beim Erzeugen aus der Kachelgröße, feste Positionen):
 *  - Kacheltext oben, darunter ein 270°-Bogen (lv_arc, min..max in Schritten,
 *    Akzentfarbe bis zum Sollwert), in der Mitte groß der Sollwert, unten in
 *    der Bogenöffnung klein „Ist …“.
 *  - Kachel ≥ 2×2 bzw. kürzere Seite ≥ 260 px: Regler direkt bedienbar.
 *  - kleiner: Bogen nur als Anzeige (sehr kleine Kacheln: kompakt als Text);
 *    Tippen öffnet die Vollbild-Karte mit großem Regler, −/+ und „Fertig“.
 *
 * Bedienung: gesendet wird beim Loslassen des Reglers bzw. 600 ms nach dem
 * letzten −/+-Tipp („soll:21.5“). Während des Drehens und 3 s nach der
 * letzten Bedienung ändern eingehende Pakete die Reglerstellung nicht (kein
 * Zurückspringen); danach zeigt die Kachel wieder das letzte Paket.
 */
#include "ui_heizung.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "mqtt_anbindung.h"
#include "schrift.h"

static const char *TAG = "heizung";

#define FARBE_KACHEL     0x2a3038
#define FARBE_AKTIV      0xf2b33d
#define FARBE_VOLL_BG    0x101418
#define FARBE_SPUR       0x3a4048
#define FARBE_TEXT_HELL  0xe8eaed
#define FARBE_TEXT_DUNKEL 0x1a1a1a

#define RUHE_MS          3000    /* nach der Bedienung Pakete nicht übernehmen */
#define ENTPRELL_MS      600     /* −/+: mehrere schnelle Tipps -> ein Auftrag */
#define VOLL_ZU_MS       60000   /* Vollbild schließen ohne Berührung */
#define DIREKT_PX        260     /* kürzere Kachelseite, ab der direkt bedient wird */
#define KOMPAKT_PX       110     /* Bogen kleiner als das: nur Text */
#define MAX_SCHRITTE     2000

static const int TEXT_STUFEN[] = {44, 40, 36, 32, 28, 24, 22, 20, 18, 16, 14};
static const int SYM_STUFEN[]  = {72, 60, 44, 30, 22};

/* ------------------------------------------------------------------ Typen */

typedef struct {
    lv_obj_t *arc;      /* NULL = kompakt (nur Text) */
    lv_obj_t *soll;     /* Sollwert groß */
    lv_obj_t *ist;      /* „Ist …“ klein, NULL = ohne Ist */
} anzeige_t;

typedef struct {
    lv_obj_t *kachel;
    int       id;
    float     min, max, schritt;
    int32_t   n;            /* Anzahl Schritte, Regler 0..n */
    int       nk;           /* Nachkommastellen */
    bool      steuerbar, ist_an, direkt;
    uint32_t  akzent, text, spur;
    char      titel[96];
    anzeige_t k;            /* Anzeige auf der Kachel */
    /* letztes Paket */
    bool      da;
    float     soll;
    char      st[48], it[48];
    /* Bedienung */
    int32_t   stelle;       /* Reglerstellung 0..n */
    int32_t   stelle_druck; /* Stellung beim Aufsetzen des Fingers */
    bool      dreht;        /* Finger auf dem Regler */
    bool      bedient;      /* weniger als RUHE_MS seit der letzten Bedienung */
    lv_timer_t *t_ruhe;
    lv_timer_t *t_senden;
} heizung_t;

/* Vollbild-Karte (höchstens eine) */
static struct {
    heizung_t  *h;
    lv_obj_t   *ov;
    anzeige_t   a;
    lv_timer_t *tick;
} s_v;

/* ------------------------------------------------------------------ Hilfen */

static int32_t zeile(const lv_font_t *f)
{
    return lv_font_get_line_height(f);
}

static int text_stufe(int px)
{
    int n = sizeof(TEXT_STUFEN) / sizeof(TEXT_STUFEN[0]);
    for (int i = 0; i < n; i++) {
        if (TEXT_STUFEN[i] <= px) return TEXT_STUFEN[i];
    }
    return TEXT_STUFEN[n - 1];
}

static int sym_stufe(int px)
{
    int n = sizeof(SYM_STUFEN) / sizeof(SYM_STUFEN[0]);
    for (int i = 0; i < n; i++) {
        if (SYM_STUFEN[i] <= px) return SYM_STUFEN[i];
    }
    return SYM_STUFEN[n - 1];
}

static float kommazahl(const cJSON *o, const char *name, float standard)
{
    const cJSON *z = cJSON_GetObjectItem(o, name);
    return cJSON_IsNumber(z) ? (float)z->valuedouble : standard;
}

static uint32_t farbe_lesen(const cJSON *o, const char *name, uint32_t standard)
{
    const cJSON *f = cJSON_GetObjectItem(o, name);
    if (cJSON_IsString(f) && f->valuestring[0] == '#') {
        return (uint32_t)strtoul(f->valuestring + 1, NULL, 16) & 0xffffff;
    }
    return standard;
}

static uint32_t text_farbe_fuer(uint32_t hintergrund)
{
    uint32_t r = (hintergrund >> 16) & 0xff, g = (hintergrund >> 8) & 0xff, b = hintergrund & 0xff;
    return (r * 299 + g * 587 + b * 114) / 1000 > 150 ? FARBE_TEXT_DUNKEL : FARBE_TEXT_HELL;
}

static void text_setzen(lv_obj_t *l, const char *t)
{
    if (l && strcmp(lv_label_get_text(l), t) != 0) {
        lv_label_set_text(l, t);
    }
}

static lv_obj_t *label_neu(lv_obj_t *eltern, const lv_font_t *f, int32_t breite)
{
    lv_obj_t *l = lv_label_create(eltern);
    lv_obj_set_style_text_font(l, f, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, breite);
    lv_obj_set_height(l, zeile(f));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, "");
    return l;
}

static float soll_aus_stelle(const heizung_t *h, int32_t s)
{
    return h->min + (float)s * h->schritt;
}

static int32_t stelle_aus_soll(const heizung_t *h, float soll)
{
    int32_t s = (int32_t)lroundf((soll - h->min) / h->schritt);
    return s < 0 ? 0 : s > h->n ? h->n : s;
}

/* Zahl mit Komma (deutsche Schreibweise) */
static void zahl_text(char *out, size_t n, float v, int nk, const char *einheit)
{
    snprintf(out, n, "%.*f%s", nk, (double)v, einheit);
    char *p = strchr(out, '.');
    if (p) {
        *p = ',';
    }
}

static bool gesperrt(const heizung_t *h)
{
    return h->dreht || h->bedient;
}

/* ------------------------------------------------------------------ Anzeige */

static void anzeige_setzen(heizung_t *h, const anzeige_t *a)
{
    if (!a->soll) {
        return;
    }
    bool aus_regler = gesperrt(h);
    bool wert_da = h->da || aus_regler;
    char t[64];
    if (aus_regler) {
        char z[24];
        zahl_text(z, sizeof(z), soll_aus_stelle(h, h->stelle), h->nk, "°");
        snprintf(t, sizeof(t), a->arc ? "%s" : "Soll %s", z);
    } else if (h->da && h->st[0]) {
        snprintf(t, sizeof(t), a->arc ? "%s" : "Soll %s", h->st);
    } else if (h->da) {
        char z[24];
        zahl_text(z, sizeof(z), h->soll, h->nk, "°");
        snprintf(t, sizeof(t), a->arc ? "%s" : "Soll %s", z);
    } else {
        strlcpy(t, "–", sizeof(t));
    }
    text_setzen(a->soll, t);

    if (a->ist) {
        if (h->it[0]) {
            snprintf(t, sizeof(t), "Ist %s", h->it);
        } else {
            t[0] = 0;
        }
        text_setzen(a->ist, t);
    }
    if (a->arc) {
        if (lv_arc_get_value(a->arc) != h->stelle) {
            lv_arc_set_value(a->arc, h->stelle);
        }
        /* ohne Paket kein Akzentbogen */
        lv_obj_set_style_arc_opa(a->arc, wert_da ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_INDICATOR);
    }
}

static void alles_zeigen(heizung_t *h)
{
    anzeige_setzen(h, &h->k);
    if (s_v.h == h) {
        anzeige_setzen(h, &s_v.a);
    }
}

/* ------------------------------------------------------------------ Bedienung */

static void senden(heizung_t *h)
{
    char t[32];
    snprintf(t, sizeof(t), "soll:%.*f", h->nk > 0 ? h->nk : 1, (double)soll_aus_stelle(h, h->stelle));
    ESP_LOGI(TAG, "Kachel %d: %s", h->id, t);
    mqtt_aktion(h->id, t);
}

/* letzte Bedienung jetzt: Pakete RUHE_MS lang nicht übernehmen */
static void bedienung(heizung_t *h)
{
    h->bedient = true;
    lv_timer_reset(h->t_ruhe);
    lv_timer_resume(h->t_ruhe);
}

static void ruhe_cb(lv_timer_t *t)
{
    heizung_t *h = lv_timer_get_user_data(t);
    lv_timer_pause(t);
    if (h->dreht || !lv_timer_get_paused(h->t_senden)) {
        lv_timer_reset(t);   /* noch in Bedienung: später erneut */
        lv_timer_resume(t);
        return;
    }
    h->bedient = false;
    if (h->da) {
        h->stelle = stelle_aus_soll(h, h->soll);
    }
    alles_zeigen(h);
}

static void senden_cb(lv_timer_t *t)
{
    heizung_t *h = lv_timer_get_user_data(t);
    lv_timer_pause(t);
    senden(h);
    bedienung(h);
}

static void ev_arc(lv_event_t *e)
{
    heizung_t *h = lv_event_get_user_data(e);
    lv_obj_t *arc = lv_event_get_target(e);
    switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
        h->dreht = true;
        h->stelle_druck = h->stelle;
        bedienung(h);
        break;
    case LV_EVENT_VALUE_CHANGED:
        h->stelle = lv_arc_get_value(arc);
        alles_zeigen(h);
        break;
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
        if (!h->dreht) {
            break;
        }
        h->dreht = false;
        bedienung(h);
        if (h->stelle != h->stelle_druck) {
            lv_timer_pause(h->t_senden);   /* offener −/+-Auftrag geht hierin auf */
            senden(h);
        }
        break;
    default:
        break;
    }
}

static void ev_schritt(lv_event_t *e)
{
    heizung_t *h = s_v.h;
    if (!h) {
        return;
    }
    int32_t d = (int32_t)(intptr_t)lv_event_get_user_data(e);
    int32_t neu = h->stelle + d;
    neu = neu < 0 ? 0 : neu > h->n ? h->n : neu;
    h->stelle = neu;
    bedienung(h);
    lv_timer_reset(h->t_senden);
    lv_timer_resume(h->t_senden);
    alles_zeigen(h);
}

/* ------------------------------------------------------------------ Regler */

/* 270°-Bogen (Standardwinkel 135..45), Akzent bis zum Sollwert */
static lv_obj_t *regler_neu(heizung_t *h, lv_obj_t *eltern, int32_t d, bool bedienbar,
                            uint32_t spur, uint32_t knopf)
{
    int32_t aw = d / 12 < 4 ? 4 : d / 12;
    int32_t kp = bedienbar ? aw / 2 : 0;    /* Knopf ragt etwas über den Bogen */
    lv_obj_t *a = lv_arc_create(eltern);
    lv_obj_set_size(a, d, d);
    lv_arc_set_rotation(a, 0);
    lv_arc_set_bg_angles(a, 135, 45);
    lv_arc_set_range(a, 0, h->n);
    lv_arc_set_value(a, h->stelle);
    lv_obj_set_style_pad_all(a, kp, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(a, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, aw, LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, lv_color_hex(spur), LV_PART_MAIN);
    lv_obj_set_style_arc_opa(a, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(a, true, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, aw, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(a, lv_color_hex(h->akzent), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(a, true, LV_PART_INDICATOR);
    lv_obj_set_style_outline_width(a, 0, LV_PART_MAIN | LV_STATE_FOCUSED);
    if (bedienbar) {
        lv_obj_set_style_bg_color(a, lv_color_hex(knopf), LV_PART_KNOB);
        lv_obj_set_style_bg_opa(a, LV_OPA_COVER, LV_PART_KNOB);
        lv_obj_set_style_pad_all(a, kp, LV_PART_KNOB);
        lv_obj_set_style_shadow_width(a, 0, LV_PART_KNOB);
        lv_obj_set_style_outline_width(a, 0, LV_PART_KNOB | LV_STATE_FOCUSED);
        /* nur der Ring nimmt Berührungen an, die Mitte bleibt frei zum Wischen */
        lv_obj_add_flag(a, LV_OBJ_FLAG_ADV_HITTEST);
        lv_obj_remove_flag(a, LV_OBJ_FLAG_SCROLL_CHAIN | LV_OBJ_FLAG_SCROLL_ON_FOCUS
                              | LV_OBJ_FLAG_CLICK_FOCUSABLE);
        lv_obj_set_ext_click_area(a, aw);
        lv_obj_add_event_cb(a, ev_arc, LV_EVENT_PRESSED, h);
        lv_obj_add_event_cb(a, ev_arc, LV_EVENT_VALUE_CHANGED, h);
        lv_obj_add_event_cb(a, ev_arc, LV_EVENT_RELEASED, h);
        lv_obj_add_event_cb(a, ev_arc, LV_EVENT_PRESS_LOST, h);
    } else {
        lv_obj_set_style_bg_opa(a, LV_OPA_TRANSP, LV_PART_KNOB);
        lv_obj_set_style_pad_all(a, 0, LV_PART_KNOB);
        lv_obj_set_style_shadow_width(a, 0, LV_PART_KNOB);
        lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
    }
    return a;
}

/* Sollwert in der Mitte, Ist in der Bogenöffnung unten */
static void regler_texte(lv_obj_t *arc, anzeige_t *a, int32_t d, const lv_font_t *fs,
                         const lv_font_t *fi, bool ist)
{
    a->arc = arc;
    a->soll = lv_label_create(arc);
    lv_obj_set_style_text_font(a->soll, fs, 0);
    lv_label_set_long_mode(a->soll, LV_LABEL_LONG_DOT);
    lv_obj_set_width(a->soll, d * 70 / 100);
    lv_obj_set_style_text_align(a->soll, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(a->soll, "–");
    lv_obj_align(a->soll, LV_ALIGN_CENTER, 0, -d / 20);
    if (ist) {
        a->ist = label_neu(arc, fi, d * 66 / 100);
        lv_obj_align(a->ist, LV_ALIGN_BOTTOM_MID, 0, 0);
    }
}

/* ------------------------------------------------------------------ Vollbild */

static void voll_schliessen(void)
{
    if (s_v.tick) {
        lv_timer_delete(s_v.tick);
    }
    if (s_v.ov) {
        lv_obj_t *o = s_v.ov;
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
        lv_obj_delete_async(o);   /* evtl. aus dem eigenen Klick-Event heraus */
    }
    memset(&s_v, 0, sizeof(s_v));
}

void ui_heizung_vollbild_schliessen(void)
{
    voll_schliessen();
}

static void voll_tick(lv_timer_t *t)
{
    (void)t;
    if (s_v.ov && lv_display_get_inactive_time(NULL) >= VOLL_ZU_MS) {
        voll_schliessen();
    }
}

static void ev_fertig(lv_event_t *e)
{
    (void)e;
    voll_schliessen();
}

/* runde Taste mit Symbol (−/+) */
static lv_obj_t *taste_neu(lv_obj_t *eltern, const char *name, int32_t g, int32_t d)
{
    lv_obj_t *t = lv_obj_create(eltern);
    lv_obj_remove_style_all(t);
    lv_obj_set_size(t, g, g);
    lv_obj_set_style_radius(t, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(t, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_20, 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_40, LV_STATE_PRESSED);
    lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS | LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_set_ext_click_area(t, g / 5);
    lv_obj_add_event_cb(t, ev_schritt, LV_EVENT_CLICKED, (void *)(intptr_t)d);
    char sym[5] = "";
    schrift_symbol_utf8(name, sym);
    lv_obj_t *l = lv_label_create(t);
    lv_obj_set_style_text_font(l, schrift_symbol(sym_stufe(g / 2)), 0);
    lv_label_set_text(l, sym);
    lv_obj_center(l);
    return t;
}

static void voll_oeffnen(heizung_t *h)
{
    voll_schliessen();
    s_v.h = h;

    int32_t sw = lv_display_get_horizontal_resolution(NULL);
    int32_t sh = lv_display_get_vertical_resolution(NULL);
    int32_t basis = sw < sh ? sw : sh;
    const int32_t m = 24;

    s_v.ov = lv_obj_create(lv_layer_top());
    lv_obj_t *ov = s_v.ov;
    lv_obj_remove_style_all(ov);
    lv_obj_set_size(ov, sw, sh);
    lv_obj_set_style_bg_color(ov, lv_color_hex(FARBE_VOLL_BG), 0);
    lv_obj_set_style_bg_opa(ov, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(ov, lv_color_hex(FARBE_TEXT_HELL), 0);
    lv_obj_add_flag(ov, LV_OBJ_FLAG_CLICKABLE);   /* Klicks nicht durchlassen */
    lv_obj_remove_flag(ov, LV_OBJ_FLAG_SCROLLABLE);

    const lv_font_t *f_titel = schrift_text(basis >= 700 ? 40 : 32);
    lv_obj_t *titel = label_neu(ov, f_titel, sw - 2 * m);
    lv_label_set_text(titel, h->titel[0] ? h->titel : "Heizung");
    lv_obj_set_pos(titel, m, m);

    /* Aufteilung: Titel oben, „Fertig“ unten, dazwischen Regler und −/+
     * (hochkant unter dem Regler, quer/quadratisch links und rechts daneben) */
    int32_t oben = m + zeile(f_titel) + m / 2;
    int32_t knopf_h = sh >= 1000 ? 120 : 96;
    int32_t frei_h = sh - oben - knopf_h - 2 * m;
    int32_t bt = basis / 6;
    bt = bt < 90 ? 90 : bt > 140 ? 140 : bt;
    int32_t d_unter = LV_MIN(sw - 2 * m, frei_h - bt - m);
    int32_t d_neben = LV_MIN(sw - 4 * m - 2 * bt, frei_h);
    bool neben = d_neben > d_unter;
    int32_t d = neben ? d_neben : d_unter;
    int32_t ax = (sw - d) / 2;
    int32_t ay = oben + (frei_h - d - (neben ? 0 : bt + m)) / 2;

    lv_obj_t *arc = regler_neu(h, ov, d, true, FARBE_SPUR, FARBE_TEXT_HELL);
    lv_obj_set_pos(arc, ax, ay);
    regler_texte(arc, &s_v.a, d, schrift_text(d >= 400 ? 72 : 48), schrift_text(d >= 400 ? 32 : 24), h->ist_an);

    lv_obj_t *minus = taste_neu(ov, "minus", bt, -1);
    lv_obj_t *plus = taste_neu(ov, "plus", bt, 1);
    if (neben) {
        lv_obj_set_pos(minus, ax - m - bt, ay + (d - bt) / 2);
        lv_obj_set_pos(plus, ax + d + m, ay + (d - bt) / 2);
    } else {
        lv_obj_set_pos(minus, sw / 2 - bt - 2 * m, ay + d + m);
        lv_obj_set_pos(plus, sw / 2 + 2 * m, ay + d + m);
    }

    lv_obj_t *ok = lv_button_create(ov);
    lv_obj_set_size(ok, LV_MIN(sw - 2 * m, 600), knopf_h);
    lv_obj_align(ok, LV_ALIGN_BOTTOM_MID, 0, -m);
    lv_obj_set_style_radius(ok, 28, 0);
    lv_obj_set_style_shadow_width(ok, 0, 0);
    lv_obj_set_style_bg_color(ok, lv_color_hex(h->akzent), 0);
    lv_obj_add_event_cb(ok, ev_fertig, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ok_lbl = lv_label_create(ok);
    lv_label_set_text(ok_lbl, "Fertig");
    lv_obj_set_style_text_font(ok_lbl, schrift_text(knopf_h >= 120 ? 48 : 40), 0);
    lv_obj_set_style_text_color(ok_lbl, lv_color_hex(text_farbe_fuer(h->akzent)), 0);
    lv_obj_center(ok_lbl);

    anzeige_setzen(h, &s_v.a);
    s_v.tick = lv_timer_create(voll_tick, 1000, NULL);
    ESP_LOGI(TAG, "Kachel %d: Vollbild", h->id);
}

static void ev_kachel(lv_event_t *e)
{
    voll_oeffnen(lv_event_get_user_data(e));
}

/* ------------------------------------------------------------------ Kachel */

/* kompakt: Text, „Soll 21,5 °C“ groß, „Ist 20,8 °C“ klein */
static void kompakt_aufbauen(heizung_t *h, lv_obj_t *box, int32_t w, int32_t hh, const lv_font_t *ft)
{
    int32_t rest = hh - (h->titel[0] ? zeile(ft) : 0);
    int n = sizeof(TEXT_STUFEN) / sizeof(TEXT_STUFEN[0]);
    const lv_font_t *fs = schrift_text(TEXT_STUFEN[n - 1]), *fi = fs;
    for (int i = 0; i < n; i++) {
        const lv_font_t *s = schrift_text(TEXT_STUFEN[i]);
        const lv_font_t *ist = schrift_text(text_stufe(TEXT_STUFEN[i] * 60 / 100));
        lv_point_t g;
        lv_text_get_size(&g, "Soll 21,5 °C", s, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (g.x <= w && zeile(s) + (h->ist_an ? zeile(ist) : 0) <= rest) {
            fs = s;
            fi = ist;
            break;
        }
    }
    h->k.soll = label_neu(box, fs, w);
    lv_label_set_text(h->k.soll, "–");
    if (h->ist_an) {
        h->k.ist = label_neu(box, fi, w);
        lv_obj_set_style_text_opa(h->k.ist, LV_OPA_80, 0);
    }
}

void *ui_heizung_erzeugen(lv_obj_t *kachel, const cJSON *cfg, int titel_px)
{
    heizung_t *h = calloc(1, sizeof(heizung_t));
    if (!h) {
        return NULL;
    }
    h->kachel = kachel;
    const cJSON *id = cJSON_GetObjectItem(cfg, "id");
    h->id = cJSON_IsNumber(id) ? id->valueint : -1;
    const cJSON *hz = cJSON_GetObjectItem(cfg, "heizung");
    h->min = kommazahl(hz, "min", 5);
    h->max = kommazahl(hz, "max", 30);
    h->schritt = kommazahl(hz, "schritt", 0.5f);
    if (!(h->schritt > 0)) {
        h->schritt = 0.5f;
    }
    if (!(h->max > h->min)) {
        h->max = h->min + 25;
    }
    float n = roundf((h->max - h->min) / h->schritt);
    h->n = n < 1 ? 1 : n > MAX_SCHRITTE ? MAX_SCHRITTE : (int32_t)n;
    /* Nachkommastellen aus der Schrittweite (1 -> 0, 0,5 -> 1, 0,25 -> 2) */
    float s = h->schritt;
    h->nk = fabsf(s - roundf(s)) < 0.001f ? 0 : fabsf(s * 10 - roundf(s * 10)) < 0.01f ? 1 : 2;
    h->steuerbar = !cJSON_IsFalse(cJSON_GetObjectItem(hz, "steuerbar"));
    h->ist_an = !cJSON_IsFalse(cJSON_GetObjectItem(hz, "ist"));
    h->akzent = farbe_lesen(cfg, "farbe_an", FARBE_AKTIV);
    h->text = text_farbe_fuer(farbe_lesen(cfg, "farbe", FARBE_KACHEL));
    const cJSON *t = cJSON_GetObjectItem(cfg, "text");
    strlcpy(h->titel, cJSON_IsString(t) ? t->valuestring : "", sizeof(h->titel));
    h->t_ruhe = lv_timer_create(ruhe_cb, RUHE_MS, h);
    h->t_senden = lv_timer_create(senden_cb, ENTPRELL_MS, h);
    if (!h->t_ruhe || !h->t_senden) {
        ui_heizung_freigeben(h);
        return NULL;
    }
    lv_timer_pause(h->t_ruhe);
    lv_timer_pause(h->t_senden);

    int32_t w = lv_obj_get_content_width(kachel);
    int32_t hh = lv_obj_get_content_height(kachel);
    int32_t kw = lv_obj_get_width(kachel), kh = lv_obj_get_height(kachel);
    const cJSON *bj = cJSON_GetObjectItem(cfg, "b"), *hj = cJSON_GetObjectItem(cfg, "h");
    int b = cJSON_IsNumber(bj) ? bj->valueint : 1, hf = cJSON_IsNumber(hj) ? hj->valueint : 1;
    h->direkt = h->steuerbar && ((b >= 2 && hf >= 2) || LV_MIN(kw, kh) >= DIREKT_PX);

    /* Inhalt in einem Behälter, der keine Berührung annimmt (Tippen/Wischen
     * gehen an die Kachel bzw. die Seite) */
    lv_obj_t *box = lv_obj_create(kachel);
    lv_obj_remove_style_all(box);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(box, w, hh);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(box, 4, 0);

    const lv_font_t *ft = schrift_text(titel_px);
    if (h->titel[0]) {
        lv_obj_t *tl = label_neu(box, ft, w);
        lv_label_set_text(tl, h->titel);
        lv_obj_set_style_text_opa(tl, LV_OPA_80, 0);
    }
    int32_t d = LV_MIN(w, hh - (h->titel[0] ? zeile(ft) + 4 : 0));
    if (d < KOMPAKT_PX && !h->direkt) {
        kompakt_aufbauen(h, box, w, hh, ft);
    } else {
        /* Spur: Textfarbe der Kachel, abgeschwächt */
        lv_obj_t *arc = regler_neu(h, box, d, h->direkt, h->text, h->text);
        lv_obj_set_style_arc_opa(arc, LV_OPA_30, LV_PART_MAIN);
        regler_texte(arc, &h->k, d, schrift_text(d >= 260 ? 48 : text_stufe(d * 22 / 100)),
                     schrift_text(text_stufe(d / 10)), h->ist_an);
    }
    if (h->steuerbar && !h->direkt) {
        lv_obj_add_event_cb(kachel, ev_kachel, LV_EVENT_CLICKED, h);
    }
    alles_zeigen(h);
    return h;
}

void ui_heizung_paket(void *griff, const cJSON *paket)
{
    heizung_t *h = griff;
    if (!h || !paket) {
        return;
    }
    const cJSON *soll = cJSON_GetObjectItem(paket, "soll");
    const cJSON *st = cJSON_GetObjectItem(paket, "st");
    const cJSON *it = cJSON_GetObjectItem(paket, "it");
    h->da = cJSON_IsNumber(soll);
    h->soll = h->da ? (float)soll->valuedouble : h->min;
    strlcpy(h->st, cJSON_IsString(st) ? st->valuestring : "", sizeof(h->st));
    strlcpy(h->it, cJSON_IsString(it) ? it->valuestring : "", sizeof(h->it));
    /* beim Drehen und kurz danach bleibt der Regler, wo der Finger ihn hingestellt hat */
    if (!gesperrt(h) && h->da) {
        h->stelle = stelle_aus_soll(h, h->soll);
    }
    alles_zeigen(h);
}

void ui_heizung_freigeben(void *griff)
{
    heizung_t *h = griff;
    if (!h) {
        return;
    }
    if (s_v.h == h) {
        voll_schliessen();
    }
    if (h->t_ruhe) {
        lv_timer_delete(h->t_ruhe);
    }
    if (h->t_senden) {
        lv_timer_delete(h->t_senden);
    }
    free(h);
}
