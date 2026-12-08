/*
 * ui_spotify.c – Kachel „spotify“ (docs/schnittstelle-kacheln-4.md, Abschnitte 4, 5, 7, 8)
 *
 * Grundsatz: Symcon rechnet, das Display zeigt. Das Paket aus
 * <topic>/spotify/<id> enthält den ganzen Zustand; das Display zählt nur die
 * Position bei Wiedergabe selbst hoch und schaltet Tasten optimistisch um.
 *
 * Layout (einmal beim Erzeugen aus der Kachelgröße berechnet, feste
 * Positionen, keine Animationen, kein Laufschrift-Text):
 *  - h = 1: Cover links (Kachelhöhe), rechts Titel, Interpret, ⏮ ⏯ ⏭,
 *    dünner Fortschrittsbalken unten.
 *  - h >= 2: Cover oben mittig, darunter Titel, Interpret, Balken, Tasten.
 *  - s = aus: „Kein Gerät aktiv“ + Taste „Gerät wählen“ (öffnet Vollbild).
 *
 * Leistung: Beim Wischen wird nur gezeichnet, was ohnehin da ist (Cover als
 * fertiges RGB565-Bild ohne Skalierung/Rundung, Labels mit „…“-Kürzung).
 * Der 1-s-Timer setzt den Balkenwert nur, wenn die Kachel sichtbar und das
 * Display wach ist; lv_bar invalidiert dabei nur den Balken.
 *
 * Optimistische Tasten: Zustand sofort umschalten (Überlagerung o_*); kommt
 * binnen 3 s ein Paket mit dem erwarteten Wert, gilt das Paket, sonst fällt
 * die Anzeige nach 3 s auf das letzte Paket zurück.
 *
 * Cover: über bild_abruf.c (HTTP + Hardware-JPEG, PSRAM-Doppelpuffer), nur
 * bei geändertem Hash „c“ und nur, wenn die Kachel sichtbar ist. Das Vollbild
 * hat ein eigenes Ziel in Vollbildgröße, das beim Schließen freigegeben wird.
 */
#include "ui_spotify.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "bild_abruf.h"
#include "mqtt_anbindung.h"
#include "schrift.h"
#include "ui.h"
#include "zeit.h"

static const char *TAG = "spotify";

#define FARBE_GRUEN     0x1ed760
#define FARBE_ROT       0xff5252
#define FARBE_LEISE     0x8a939e
#define FARBE_VOLL_BG   0x101418
#define FARBE_FLAECHE   0x2a3038
#define FARBE_SPUR      0x3a4048

#define OPT_MS          3000    /* Rückfall optimistischer Tasten */
#define VOLL_ZU_MS      60000   /* Vollbild schließen ohne Berührung */
#define COVER_WDH_MS    10000   /* Cover nach Fehler erneut versuchen */
#define MAX_DEV         16
#define MAX_FAV         16
#define LISTE_NAME        64

enum { S_AUS, S_PAUSE, S_PLAY };
enum {
    D_PREV = 1 << 0, D_NEXT = 1 << 1, D_SEEK = 1 << 2, D_SH = 1 << 3,
    D_RP = 1 << 4, D_PAUSE = 1 << 5, D_PLAY = 1 << 6,
};

/* ------------------------------------------------------------------ Typen */

typedef struct {
    int      s;
    char     t[256], a[256], al[256];   /* je ≤ 80 Zeichen UTF-8 */
    char     dev[96];
    char     c[12];
    char     err[192];
    int      len;                       /* s */
    int      vol;
    bool     vol_ok;
    int      sh, rp;
    int      like;                      /* -1 = unbekannt */
    uint32_t dis;
} zustand_t;

typedef struct {
    bool     aktiv;
    int      wert;
    uint32_t seit;
} opt_t;

/* Cover-Anzeige (Kachel oder Vollbild) */
typedef struct {
    bild_ziel_t *bz;
    lv_obj_t    *img;        /* NULL = gelöscht */
    lv_obj_t    *sym;        /* Platzhalter „music“ */
    int          px;         /* Kantenlänge (Vielfaches von 16), 0 = kein Cover */
    char         ist[12];    /* angezeigter Hash */
    char         auftrag[12];/* Hash des laufenden/letzten Auftrags */
    bool         fehler;
    uint32_t     fehler_tick;
} cover_t;

typedef struct {
    int         id;
    lv_obj_t   *kachel, *box;
    lv_timer_t *timer;

    /* Kachel */
    lv_obj_t   *spiel, *aus;
    lv_obj_t   *cover_box;
    lv_obj_t   *logo, *titel, *interpret, *balken;
    lv_obj_t   *t_prev, *t_play, *t_next;
    lv_obj_t   *aus_text, *aus_err, *aus_knopf;
    bool        err_an;
    cover_t     cover;
    char        cover_basis[224];        /* "" = Cover aus */

    /* Zustand */
    zustand_t   p;
    bool        p_da;
    int32_t     p_pos_ms;
    uint32_t    p_tick;
    opt_t       o_s, o_sh, o_rp, o_like, o_vol;
    int32_t     o_pos_ms;
    uint32_t    o_tick;

    /* Listen (nur beim Öffnen des Vollbilds angefordert) */
    bool        liste_da;
    int         n_dev, n_fav;
    char        dev[MAX_DEV][LISTE_NAME];
    bool        dev_an[MAX_DEV];
    char        fav[MAX_FAV][LISTE_NAME];
} spotify_t;

/* Vollbild (immer nur eines) */
typedef struct {
    spotify_t *sp;           /* Besitzer, NULL = zu */
    lv_obj_t  *ov;
    lv_obj_t  *dev_lbl, *titel, *interpret, *album;
    lv_obj_t  *seek, *zeit_pos, *zeit_len;
    lv_obj_t  *t_sh, *t_prev, *t_play, *t_next, *t_rp, *t_like;
    lv_obj_t  *vol_sym, *vol;
    lv_obj_t  *k_dev, *k_fav;
    lv_obj_t  *liste, *liste_inhalt, *liste_titel;
    int        liste_art;    /* 0 zu, 1 Geräte, 2 Favoriten */
    lv_timer_t *tick;
    cover_t    cover;
    bool       err_an;
    int        len_alt;
    int        pos_alt;
    const lv_font_t *f_liste;
} voll_t;

static voll_t s_v;

/* Symbole (UTF-8, einmal ermittelt) */
static char SYM_PLAY[5], SYM_PAUSE[5], SYM_PREV[5], SYM_NEXT[5], SYM_HERZ[5], SYM_SH[5],
            SYM_RP[5], SYM_ZU[5], SYM_VOL[5], SYM_VOL_AUS[5], SYM_MUSIK[5], SYM_LISTE[5],
            SYM_GERAET[5], SYM_HAKEN[5];

/* gleiche Stufen wie ui.c (jede Größe kostet Speicher im Schrift-Cache) */
static const int TEXT_STUFEN[] = {44, 40, 36, 32, 28, 24, 22, 20, 18, 16, 14};
static const int SYM_STUFEN[]  = {72, 60, 44, 30, 22};

/* ------------------------------------------------------------------ Hilfen */

static void symbole_laden(void)
{
    static bool geladen;
    if (geladen) return;
    geladen = true;
    schrift_symbol_utf8("play", SYM_PLAY);
    schrift_symbol_utf8("pause", SYM_PAUSE);
    schrift_symbol_utf8("backward-step", SYM_PREV);
    schrift_symbol_utf8("forward-step", SYM_NEXT);
    schrift_symbol_utf8("heart", SYM_HERZ);
    schrift_symbol_utf8("shuffle", SYM_SH);
    schrift_symbol_utf8("repeat", SYM_RP);
    schrift_symbol_utf8("xmark", SYM_ZU);
    schrift_symbol_utf8("volume-high", SYM_VOL);
    schrift_symbol_utf8("volume-xmark", SYM_VOL_AUS);
    /* „spotify“ ist ein Markensymbol und nicht in Font Awesome Free Solid */
    schrift_symbol_utf8("music", SYM_MUSIK);
    schrift_symbol_utf8("list", SYM_LISTE);
    schrift_symbol_utf8("computer", SYM_GERAET);
    schrift_symbol_utf8("check", SYM_HAKEN);
}

static int text_stufe(int px)
{
    int n = sizeof(TEXT_STUFEN) / sizeof(TEXT_STUFEN[0]);
    for (int i = 0; i < n; i++) {
        if (TEXT_STUFEN[i] <= px) return TEXT_STUFEN[i];
    }
    return TEXT_STUFEN[n - 1];
}

/* nächstkleinere Textstufe (oder die kleinste) */
static int text_kleiner(int px)
{
    return text_stufe(px - 1);
}

static int sym_stufe(int px)
{
    int n = sizeof(SYM_STUFEN) / sizeof(SYM_STUFEN[0]);
    for (int i = 0; i < n; i++) {
        if (SYM_STUFEN[i] <= px) return SYM_STUFEN[i];
    }
    return SYM_STUFEN[n - 1];
}

static int sym_kleiner(int px)
{
    return sym_stufe(px - 1);
}

static int32_t zeile(const lv_font_t *f)
{
    return lv_font_get_line_height(f);
}

static void sichtbar(lv_obj_t *o, bool ja)
{
    if (!o || ja != lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    if (ja) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void gesperrt(lv_obj_t *o, bool ja)
{
    if (!o || ja == lv_obj_has_state(o, LV_STATE_DISABLED)) return;
    if (ja) lv_obj_add_state(o, LV_STATE_DISABLED);
    else    lv_obj_remove_state(o, LV_STATE_DISABLED);
}

/* Text nur bei Änderung setzen (sonst unnötiges Neuzeichnen) */
static void text_setzen(lv_obj_t *l, const char *t)
{
    if (l && strcmp(lv_label_get_text(l), t) != 0) {
        lv_label_set_text(l, t);
    }
}

static void farbe_setzen(lv_obj_t *o, uint32_t rgb)
{
    if (!o) return;
    lv_color_t c = lv_color_hex(rgb);
    if (!lv_color_eq(lv_obj_get_style_text_color(o, LV_PART_MAIN), c)) {
        lv_obj_set_style_text_color(o, c, 0);
    }
}

static void zeit_text(char *out, size_t n, int s)
{
    if (s < 0) s = 0;
    if (s >= 3600) snprintf(out, n, "%d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
    else           snprintf(out, n, "%d:%02d", s / 60, s % 60);
}

static const char *str(const cJSON *o, const char *name)
{
    const cJSON *j = cJSON_GetObjectItemCaseSensitive(o, name);
    return cJSON_IsString(j) && j->valuestring ? j->valuestring : "";
}

static int zahl(const cJSON *o, const char *name, int standard)
{
    const cJSON *j = cJSON_GetObjectItemCaseSensitive(o, name);
    return cJSON_IsNumber(j) ? j->valueint : standard;
}

static void senden(spotify_t *sp, const char *fmt, int wert)
{
    char t[24];
    snprintf(t, sizeof(t), fmt, wert);
    mqtt_aktion(sp->id, t);
}

/* Label als Taste (Symbol), mit Druck- und Sperr-Darstellung */
static lv_obj_t *taste_neu(lv_obj_t *eltern, const char *sym, const lv_font_t *f,
                           lv_event_cb_t cb, void *nutzer)
{
    lv_obj_t *l = lv_label_create(eltern);
    lv_obj_set_style_text_font(l, f, 0);
    lv_label_set_text(l, sym);
    lv_obj_add_flag(l, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_SCROLL_ON_FOCUS | LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_set_ext_click_area(l, zeile(f) / 2 + 10);
    lv_obj_set_style_opa(l, LV_OPA_60, LV_STATE_PRESSED);
    lv_obj_set_style_opa(l, LV_OPA_30, LV_STATE_DISABLED);
    lv_obj_add_event_cb(l, cb, LV_EVENT_CLICKED, nutzer);
    return l;
}

/* Fläche mit Beschriftung als Taste */
static lv_obj_t *knopf_neu(lv_obj_t *eltern, const char *text, const lv_font_t *f,
                           lv_event_cb_t cb, void *nutzer)
{
    lv_obj_t *k = lv_obj_create(eltern);
    lv_obj_remove_style_all(k);
    lv_obj_set_size(k, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(k, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(k, LV_OPA_20, 0);
    lv_obj_set_style_bg_opa(k, LV_OPA_40, LV_STATE_PRESSED);
    lv_obj_set_style_radius(k, 12, 0);
    lv_obj_set_style_pad_hor(k, zeile(f) * 2 / 3, 0);
    lv_obj_set_style_pad_ver(k, zeile(f) / 3, 0);
    lv_obj_add_flag(k, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(k, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_add_event_cb(k, cb, LV_EVENT_CLICKED, nutzer);
    lv_obj_t *l = lv_label_create(k);
    lv_obj_set_style_text_font(l, f, 0);
    lv_label_set_text(l, text);
    lv_obj_center(l);
    return k;
}

static lv_obj_t *label_neu(lv_obj_t *eltern, const lv_font_t *f, int32_t breite, lv_text_align_t ausr)
{
    lv_obj_t *l = lv_label_create(eltern);
    lv_obj_set_style_text_font(l, f, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, breite);
    lv_obj_set_height(l, zeile(f));
    lv_obj_set_style_text_align(l, ausr, 0);
    lv_label_set_text(l, "");
    return l;
}

static lv_obj_t *leer_neu(lv_obj_t *eltern)
{
    lv_obj_t *o = lv_obj_create(eltern);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static lv_obj_t *regler_neu(lv_obj_t *eltern, int32_t hoehe)
{
    lv_obj_t *s = lv_slider_create(eltern);
    lv_obj_set_height(s, hoehe);
    lv_obj_set_style_bg_color(s, lv_color_hex(FARBE_SPUR), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(s, hoehe / 2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, lv_color_hex(FARBE_GRUEN), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(s, hoehe / 2, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, lv_color_white(), LV_PART_KNOB);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_pad_all(s, hoehe / 2 + 2, LV_PART_KNOB);
    lv_obj_set_style_shadow_width(s, 0, LV_PART_KNOB);
    lv_obj_set_style_outline_width(s, 0, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_opa(s, LV_OPA_30, LV_PART_MAIN | LV_STATE_DISABLED);
    lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLL_ON_FOCUS | LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
    lv_obj_set_ext_click_area(s, 20);
    return s;
}

/* ------------------------------------------------------------------ Zustand */

static int eff_s(const spotify_t *sp)
{
    if (!sp->p_da) return S_AUS;
    if (sp->p.s != S_AUS && sp->o_s.aktiv) return sp->o_s.wert ? S_PLAY : S_PAUSE;
    return sp->p.s;
}
static int eff_sh(const spotify_t *sp)   { return sp->o_sh.aktiv ? sp->o_sh.wert : sp->p.sh; }
static int eff_rp(const spotify_t *sp)   { return sp->o_rp.aktiv ? sp->o_rp.wert : sp->p.rp; }
static int eff_like(const spotify_t *sp) { return sp->o_like.aktiv ? sp->o_like.wert : sp->p.like; }
static int eff_vol(const spotify_t *sp)  { return sp->o_vol.aktiv ? sp->o_vol.wert : sp->p.vol; }

/* aktuelle Position in ms (lokal hochgezählt) */
static int32_t pos_ms(const spotify_t *sp)
{
    int32_t basis;
    uint32_t tick;
    bool laeuft;
    if (sp->o_s.aktiv && sp->p.s != S_AUS) {
        basis = sp->o_pos_ms; tick = sp->o_tick; laeuft = sp->o_s.wert != 0;
    } else {
        basis = sp->p_pos_ms; tick = sp->p_tick; laeuft = sp->p.s == S_PLAY;
    }
    int64_t v = basis + (laeuft ? (int64_t)lv_tick_elaps(tick) : 0);
    int64_t max = (int64_t)sp->p.len * 1000;
    if (v > max) v = max;
    if (v < 0) v = 0;
    return (int32_t)v;
}

static void opt_setzen(opt_t *o, int wert)
{
    o->aktiv = true;
    o->wert = wert;
    o->seit = lv_tick_get();
}

/* true, wenn eine Überlagerung abgelaufen ist */
static bool opt_ablauf(opt_t *o)
{
    if (o->aktiv && lv_tick_elaps(o->seit) >= OPT_MS) {
        o->aktiv = false;
        return true;
    }
    return false;
}

/* passendes Paket bestätigt die Überlagerung */
static void opt_pruefen(opt_t *o, int wert)
{
    if (o->aktiv && o->wert == wert) o->aktiv = false;
}

static bool sichtbar_wach(const spotify_t *sp)
{
    return sp->box && ui_wach() && lv_obj_get_screen(sp->box) == lv_screen_active()
        && lv_obj_is_visible(sp->box);
}

/* ------------------------------------------------------------------ Cover */

static void cover_platzhalter(cover_t *c, bool platzhalter)
{
    sichtbar(c->sym, platzhalter);
    sichtbar(c->img, !platzhalter);
}

/* Rückruf aus bild_abruf.c (unter Display-Lock) */
static void cover_fertig(void *nutzer, const lv_image_dsc_t *bild)
{
    cover_t *c = nutzer;
    if (!c || !c->img) return;
    if (bild) {
        lv_image_set_src(c->img, bild);
        strlcpy(c->ist, c->auftrag, sizeof(c->ist));
        c->fehler = false;
        cover_platzhalter(c, false);
    } else {
        ESP_LOGW(TAG, "Cover %s nicht geladen", c->auftrag);
        c->fehler = true;
        c->fehler_tick = lv_tick_get();
        c->ist[0] = 0;
        cover_platzhalter(c, true);
    }
}

/* Cover gemäß Hash „soll“ laden bzw. ausblenden. Nur aufrufen, wenn das Ziel
 * sichtbar ist (Ausblenden geht immer). */
static void cover_pruefen(cover_t *c, const char *soll, const char *basis, bool laden)
{
    if (!c->bz || !c->img) return;
    if (!soll[0]) {
        if (c->ist[0] || !lv_obj_has_flag(c->img, LV_OBJ_FLAG_HIDDEN)) {
            lv_image_set_src(c->img, NULL);
            cover_platzhalter(c, true);
            c->ist[0] = 0;
            bild_ziel_leeren(c->bz);    /* nur das aktuelle Cover halten */
        }
        c->fehler = false;
        return;
    }
    if (!laden || strcmp(soll, c->ist) == 0 || bild_ziel_beschaeftigt(c->bz)) return;
    if (c->fehler && strcmp(c->auftrag, soll) == 0 && lv_tick_elaps(c->fehler_tick) < COVER_WDH_MS) return;
    if (bild_auftrag(c->bz, basis, c->px, c->px)) {
        strlcpy(c->auftrag, soll, sizeof(c->auftrag));
        c->fehler = false;
    }
}

/* Cover-Fläche: dunkle Fläche, Platzhalter-Symbol, Bild (ohne Skalierung) */
static lv_obj_t *cover_flaeche(lv_obj_t *eltern, cover_t *c, int px)
{
    lv_obj_t *b = leer_neu(eltern);
    lv_obj_set_size(b, px, px);
    lv_obj_set_style_bg_color(b, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_20, 0);

    c->sym = lv_label_create(b);
    lv_obj_set_style_text_font(c->sym, schrift_symbol(sym_stufe(px / 2)), 0);
    lv_obj_set_style_text_color(c->sym, lv_color_hex(FARBE_LEISE), 0);
    lv_label_set_text(c->sym, SYM_MUSIK);
    lv_obj_center(c->sym);

    c->img = lv_image_create(b);
    lv_obj_set_size(c->img, px, px);
    lv_obj_center(c->img);
    lv_image_set_inner_align(c->img, LV_IMAGE_ALIGN_CENTER);   /* Modul liefert px x px */
    lv_obj_remove_flag(c->img, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(c->img, LV_OBJ_FLAG_HIDDEN);
    c->px = px;
    return b;
}

/* ------------------------------------------------------------------ Vollbild: Vorwärts */

static void voll_oeffnen(spotify_t *sp);
static void voll_schliessen(void);
static void voll_zeigen(void);
static void voll_fortschritt(void);
static void liste_fuellen(void);

/* ------------------------------------------------------------------ Darstellung Kachel */

static void kachel_fortschritt(spotify_t *sp)
{
    if (!sp->balken || eff_s(sp) == S_AUS) return;
    int v = sp->p.len > 0 ? (int)((int64_t)pos_ms(sp) / sp->p.len) : 0;   /* ‰ */
    if (lv_bar_get_value(sp->balken) != v) {
        lv_bar_set_value(sp->balken, v, LV_ANIM_OFF);
    }
}

static void kachel_zeigen(spotify_t *sp)
{
    if (!sp->box) return;
    int s = eff_s(sp);
    bool aus = s == S_AUS;
    sichtbar(sp->spiel, !aus);
    sichtbar(sp->aus, aus);
    if (aus) {
        text_setzen(sp->aus_text, sp->p_da ? "Kein Gerät aktiv" : "Spotify");
        text_setzen(sp->aus_err, sp->p.err);
        sichtbar(sp->aus_err, sp->p.err[0] != 0);
        sichtbar(sp->aus_knopf, sp->p_da);
        return;
    }
    text_setzen(sp->titel, sp->p.t);
    bool err = sp->p.err[0] != 0;
    text_setzen(sp->interpret, err ? sp->p.err : sp->p.a);
    if (err != sp->err_an) {
        sp->err_an = err;
        if (err) lv_obj_set_style_text_color(sp->interpret, lv_color_hex(FARBE_ROT), 0);
        else     lv_obj_remove_local_style_prop(sp->interpret, LV_STYLE_TEXT_COLOR, 0);
    }
    text_setzen(sp->t_play, s == S_PLAY ? SYM_PAUSE : SYM_PLAY);
    gesperrt(sp->t_prev, sp->p.dis & D_PREV);
    gesperrt(sp->t_next, sp->p.dis & D_NEXT);
    gesperrt(sp->t_play, sp->p.dis & (s == S_PLAY ? D_PAUSE : D_PLAY));
    kachel_fortschritt(sp);
}

static void zeigen(spotify_t *sp)
{
    kachel_zeigen(sp);
    if (s_v.sp == sp) voll_zeigen();
}

/* ------------------------------------------------------------------ Bedienung */

static void play_pause(spotify_t *sp)
{
    int s = eff_s(sp);
    if (s == S_AUS) return;
    bool play = s != S_PLAY;
    if (sp->p.dis & (play ? D_PLAY : D_PAUSE)) return;
    sp->o_pos_ms = pos_ms(sp);
    sp->o_tick = lv_tick_get();
    opt_setzen(&sp->o_s, play ? 1 : 0);
    mqtt_aktion(sp->id, play ? "play" : "pause");
    zeigen(sp);
}

static void ev_play(lv_event_t *e)
{
    play_pause(lv_event_get_user_data(e));
}

static void ev_prev(lv_event_t *e)
{
    spotify_t *sp = lv_event_get_user_data(e);
    if (eff_s(sp) == S_AUS || (sp->p.dis & D_PREV)) return;
    mqtt_aktion(sp->id, "prev");
}

static void ev_next(lv_event_t *e)
{
    spotify_t *sp = lv_event_get_user_data(e);
    if (eff_s(sp) == S_AUS || (sp->p.dis & D_NEXT)) return;
    mqtt_aktion(sp->id, "next");
}

static void ev_kachel(lv_event_t *e)
{
    voll_oeffnen(lv_event_get_user_data(e));
}

/* ------------------------------------------------------------------ Kachel aufbauen */

static void box_geloescht(lv_event_t *e)
{
    spotify_t *sp = lv_event_get_user_data(e);
    if (sp->kachel) {
        lv_obj_remove_event_cb_with_user_data(sp->kachel, ev_kachel, sp);
        sp->kachel = NULL;
    }
    if (sp->timer) {
        lv_timer_delete(sp->timer);
        sp->timer = NULL;
    }
    sp->cover.img = NULL;
    sp->cover.sym = NULL;
    bild_ziel_verwerfen(sp->cover.bz);
    sp->box = NULL;
    sp->spiel = sp->aus = sp->cover_box = NULL;
    sp->logo = sp->titel = sp->interpret = sp->balken = NULL;
    sp->t_prev = sp->t_play = sp->t_next = NULL;
    sp->aus_text = sp->aus_err = sp->aus_knopf = NULL;
}

static void tasten_neu(spotify_t *sp, lv_obj_t *eltern, const lv_font_t *fs)
{
    sp->t_prev = taste_neu(eltern, SYM_PREV, fs, ev_prev, sp);
    sp->t_play = taste_neu(eltern, SYM_PLAY, fs, ev_play, sp);
    sp->t_next = taste_neu(eltern, SYM_NEXT, fs, ev_next, sp);
}

/* drei Tasten mittig um x_mitte in Zeile y (Mittelpunkte im Abstand d) */
static void tasten_setzen(spotify_t *sp, int32_t x_mitte, int32_t y, int32_t d, int32_t hoehe)
{
    /* feste Breite statt Layout-Durchlauf: Symbole sind höchstens ~1,25 em breit */
    lv_obj_t *t[3] = {sp->t_prev, sp->t_play, sp->t_next};
    for (int i = 0; i < 3; i++) {
        int32_t b = hoehe * 5 / 4;
        lv_obj_set_width(t[i], b);
        lv_obj_set_style_text_align(t[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(t[i], x_mitte + (i - 1) * d - b / 2, y);
    }
}

static void titel_zeile(spotify_t *sp, lv_obj_t *eltern, const lv_font_t *ft, int32_t x, int32_t y,
                        int32_t breite, lv_text_align_t ausr)
{
    sp->logo = lv_label_create(eltern);
    lv_obj_set_style_text_font(sp->logo, ft, 0);   /* Symbol über die Fallback-Schrift */
    lv_obj_set_style_text_color(sp->logo, lv_color_hex(FARBE_GRUEN), 0);
    lv_label_set_text(sp->logo, SYM_MUSIK);
    lv_point_t g;
    lv_text_get_size(&g, SYM_MUSIK, ft, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    int32_t lb = g.x + 6;
    lv_obj_set_pos(sp->logo, x, y);
    sp->titel = label_neu(eltern, ft, breite - lb, ausr);
    lv_obj_set_pos(sp->titel, x + lb, y);
}

static void aus_bauen(spotify_t *sp, int32_t w, int32_t h, const lv_font_t *f, const lv_font_t *fk)
{
    sp->aus = leer_neu(sp->box);
    lv_obj_set_size(sp->aus, w, h);
    lv_obj_set_flex_flow(sp->aus, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(sp->aus, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(sp->aus, h < 120 ? 2 : 8, 0);
    sp->aus_text = label_neu(sp->aus, f, w, LV_TEXT_ALIGN_CENTER);
    sp->aus_err = label_neu(sp->aus, fk, w, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_style_text_color(sp->aus_err, lv_color_hex(FARBE_ROT), 0);
    char t[48];
    snprintf(t, sizeof(t), "%s  Gerät wählen", SYM_GERAET);
    sp->aus_knopf = knopf_neu(sp->aus, t, fk, ev_kachel, sp);
}

/* h = 1: Cover links, rechts Text und Tasten, Balken unten */
static void layout_quer(spotify_t *sp, int32_t w, int32_t h)
{
    int32_t c = sp->cover_basis[0] ? (h & ~15) : 0;
    if (c < 32 || c > w / 2) c = 0;
    int32_t x0 = c ? c + 10 : 0;
    int32_t rb = w - x0;

    int ft = text_stufe(h / 5), fa = text_kleiner(ft), fs = sym_stufe(h * 2 / 5);
    const int32_t bh = 4, luft = 2;
    for (int i = 0; i < 12; i++) {
        int32_t bedarf = zeile(schrift_text(ft)) + zeile(schrift_text(fa)) + zeile(schrift_symbol(fs)) + bh + 3 * luft;
        if (bedarf <= h) break;
        /* Tasten haben Vorrang: zuerst den Text verkleinern */
        if (ft > 16) { ft = text_kleiner(ft); fa = text_kleiner(ft); }
        else if (fs > SYM_STUFEN[4]) fs = sym_kleiner(fs);
        else break;
    }
    const lv_font_t *f_t = schrift_text(ft), *f_a = schrift_text(fa), *f_s = schrift_symbol(fs);
    int32_t frei = h - (zeile(f_t) + zeile(f_a) + zeile(f_s) + bh);
    int32_t abst = frei > 0 ? frei / 3 : 0;

    sp->spiel = leer_neu(sp->box);
    lv_obj_set_size(sp->spiel, w, h);
    if (c) {
        sp->cover_box = cover_flaeche(sp->spiel, &sp->cover, c);
        lv_obj_set_pos(sp->cover_box, 0, (h - c) / 2);
    }
    int32_t y = 0;
    titel_zeile(sp, sp->spiel, f_t, x0, y, rb, LV_TEXT_ALIGN_LEFT);
    y += zeile(f_t);
    sp->interpret = label_neu(sp->spiel, f_a, rb, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_style_text_opa(sp->interpret, LV_OPA_70, 0);
    lv_obj_set_pos(sp->interpret, x0, y);
    y += zeile(f_a) + abst;
    tasten_neu(sp, sp->spiel, f_s);
    int32_t d = rb / 3;
    if (d > zeile(f_s) * 2) d = zeile(f_s) * 2;
    tasten_setzen(sp, x0 + rb / 2, y, d, zeile(f_s));

    sp->balken = lv_bar_create(sp->spiel);
    lv_obj_set_size(sp->balken, rb, bh);
    lv_obj_set_pos(sp->balken, x0, h - bh);

    aus_bauen(sp, w, h, f_a, schrift_text(text_kleiner(fa)));
}

/* h >= 2: Cover oben mittig, darunter Titel, Interpret, Balken, Tasten */
static void layout_hoch(spotify_t *sp, int32_t w, int32_t h)
{
    int ft = text_stufe(w / 11), fa, fs = sym_stufe(w / 5);
    if (ft > 32) ft = 32;
    fa = text_kleiner(ft);
    const int32_t bh = 6, luft = 6;
    int32_t text_h = 0;
    for (int i = 0; i < 12; i++) {
        text_h = zeile(schrift_text(ft)) + zeile(schrift_text(fa)) + bh + zeile(schrift_symbol(fs)) + 4 * luft;
        if (text_h <= h * 3 / 5 || (ft <= 14 && fs <= SYM_STUFEN[4])) break;
        /* Tasten haben Vorrang (mind. 44 px), das Cover wird kleiner */
        if (ft > 18) { ft = text_kleiner(ft); fa = text_kleiner(ft); }
        else if (fs > 44) fs = sym_kleiner(fs);
        else if (ft > 14) { ft = text_kleiner(ft); fa = text_kleiner(ft); }
        else fs = sym_kleiner(fs);
    }
    const lv_font_t *f_t = schrift_text(ft), *f_a = schrift_text(fa), *f_s = schrift_symbol(fs);

    int32_t c = 0;
    if (sp->cover_basis[0]) {
        c = h - text_h;
        if (c > w) c = w;
        c &= ~15;
        if (c < 48) c = 0;
    }
    int32_t gesamt = c + text_h;
    int32_t y = (h - gesamt) / 2;
    if (y < 0) y = 0;

    sp->spiel = leer_neu(sp->box);
    lv_obj_set_size(sp->spiel, w, h);
    if (c) {
        sp->cover_box = cover_flaeche(sp->spiel, &sp->cover, c);
        lv_obj_set_pos(sp->cover_box, (w - c) / 2, y);
        y += c + luft;
    }
    titel_zeile(sp, sp->spiel, f_t, 0, y, w, LV_TEXT_ALIGN_CENTER);
    y += zeile(f_t) + luft / 2;
    sp->interpret = label_neu(sp->spiel, f_a, w, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_style_text_opa(sp->interpret, LV_OPA_70, 0);
    lv_obj_set_pos(sp->interpret, 0, y);
    y += zeile(f_a) + luft;
    sp->balken = lv_bar_create(sp->spiel);
    lv_obj_set_size(sp->balken, w, bh);
    lv_obj_set_pos(sp->balken, 0, y);
    y += bh + luft;
    tasten_neu(sp, sp->spiel, f_s);
    int32_t d = w / 3;
    if (d > zeile(f_s) * 5 / 2) d = zeile(f_s) * 5 / 2;
    tasten_setzen(sp, w / 2, y, d, zeile(f_s));

    aus_bauen(sp, w, h, f_t, f_a);
}

static void balken_stil(lv_obj_t *b)
{
    if (!b) return;
    lv_bar_set_range(b, 0, 1000);
    lv_obj_set_style_bg_color(b, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, LV_OPA_20, LV_PART_MAIN);
    lv_obj_set_style_radius(b, 2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(b, lv_color_hex(FARBE_GRUEN), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(b, 2, LV_PART_INDICATOR);
    lv_obj_set_style_anim_duration(b, 0, 0);
}

/* ------------------------------------------------------------------ Timer */

static void kachel_tick(lv_timer_t *t)
{
    spotify_t *sp = lv_timer_get_user_data(t);
    bool neu = opt_ablauf(&sp->o_s) | opt_ablauf(&sp->o_sh) | opt_ablauf(&sp->o_rp)
             | opt_ablauf(&sp->o_like) | opt_ablauf(&sp->o_vol);
    if (neu) zeigen(sp);
    if (!ui_wach()) return;
    if (sichtbar_wach(sp) && !(s_v.sp && s_v.ov)) {
        kachel_fortschritt(sp);
        cover_pruefen(&sp->cover, sp->p.c, sp->cover_basis, true);
    }
}

/* ------------------------------------------------------------------ Schnittstelle */

void *ui_spotify_erzeugen(lv_obj_t *kachel, const cJSON *kachel_cfg)
{
    if (!kachel) return NULL;
    symbole_laden();
    spotify_t *sp = heap_caps_calloc(1, sizeof(*sp), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!sp) return NULL;
    sp->kachel = kachel;
    sp->id = zahl(kachel_cfg, "id", -1);
    sp->p.like = -1;
    sp->p.vol_ok = true;

    const cJSON *sc = cJSON_GetObjectItemCaseSensitive(kachel_cfg, "spotify");
    int port = zahl(sc, "port", 3777);
    if (port < 1 || port > 65535) port = 3777;
    const char *pfad = str(sc, "cover");
    if (pfad[0] && !bild_basis_url(sp->cover_basis, sizeof(sp->cover_basis), port, pfad)) {
        ESP_LOGW(TAG, "Kachel %d: Cover-Pfad/Server ungültig", sp->id);
    }

    int32_t w = lv_obj_get_content_width(kachel), h = lv_obj_get_content_height(kachel);
    if (w < 40) w = 40;
    if (h < 40) h = 40;

    sp->box = leer_neu(kachel);
    lv_obj_set_size(sp->box, w, h);
    lv_obj_center(sp->box);
    lv_obj_add_event_cb(sp->box, box_geloescht, LV_EVENT_DELETE, sp);

    if (zahl(kachel_cfg, "h", 1) <= 1) layout_quer(sp, w, h);
    else                                layout_hoch(sp, w, h);
    balken_stil(sp->balken);

    if (sp->cover_box && sp->cover_basis[0]) {
        sp->cover.bz = bild_ziel_neu(cover_fertig, &sp->cover);
    }

    lv_obj_add_flag(kachel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(kachel, ev_kachel, LV_EVENT_CLICKED, sp);

    kachel_zeigen(sp);
    sp->timer = lv_timer_create(kachel_tick, 1000, sp);
    return sp;
}

static uint32_t dis_lesen(const cJSON *dis)
{
    static const struct { const char *n; uint32_t bit; } T[] = {
        {"prev", D_PREV}, {"next", D_NEXT}, {"seek", D_SEEK}, {"sh", D_SH},
        {"rp", D_RP}, {"pause", D_PAUSE}, {"play", D_PLAY},
    };
    uint32_t m = 0;
    const cJSON *e;
    cJSON_ArrayForEach(e, dis) {
        if (!cJSON_IsString(e)) continue;
        for (size_t i = 0; i < sizeof(T) / sizeof(T[0]); i++) {
            if (strcmp(e->valuestring, T[i].n) == 0) m |= T[i].bit;
        }
    }
    return m;
}

void ui_spotify_paket(void *h, const cJSON *paket)
{
    spotify_t *sp = h;
    if (!sp || !paket) return;
    zustand_t *p = &sp->p;
    const char *s = str(paket, "s");
    p->s = strcmp(s, "play") == 0 ? S_PLAY : strcmp(s, "pause") == 0 ? S_PAUSE : S_AUS;
    strlcpy(p->t, str(paket, "t"), sizeof(p->t));
    strlcpy(p->a, str(paket, "a"), sizeof(p->a));
    strlcpy(p->al, str(paket, "al"), sizeof(p->al));
    strlcpy(p->dev, str(paket, "dev"), sizeof(p->dev));
    strlcpy(p->c, str(paket, "c"), sizeof(p->c));
    strlcpy(p->err, str(paket, "err"), sizeof(p->err));
    p->len = zahl(paket, "len", 0);
    if (p->len < 0) p->len = 0;
    p->vol = zahl(paket, "vol", 0);
    if (p->vol < 0) p->vol = 0;
    if (p->vol > 100) p->vol = 100;
    p->vol_ok = zahl(paket, "vol_ok", 1) != 0;
    p->sh = zahl(paket, "sh", 0) ? 1 : 0;
    p->rp = zahl(paket, "rp", 0);
    if (p->rp < 0 || p->rp > 2) p->rp = 0;
    const cJSON *like = cJSON_GetObjectItemCaseSensitive(paket, "like");
    p->like = cJSON_IsNumber(like) ? (like->valueint ? 1 : 0) : -1;
    p->dis = dis_lesen(cJSON_GetObjectItemCaseSensitive(paket, "dis"));

    /* Position zum Zeitpunkt ts; bei Wiedergabe bis jetzt hochrechnen */
    int64_t ms = (int64_t)zahl(paket, "pos", 0) * 1000;
    const cJSON *ts = cJSON_GetObjectItemCaseSensitive(paket, "ts");
    if (p->s == S_PLAY && cJSON_IsNumber(ts) && ts->valuedouble > 1e9 && zeit_gueltig()) {
        double diff = (double)time(NULL) - ts->valuedouble;
        if (diff > 0 && diff < 24 * 3600) ms += (int64_t)(diff * 1000);
    }
    if (ms > (int64_t)p->len * 1000) ms = (int64_t)p->len * 1000;
    if (ms < 0) ms = 0;
    sp->p_pos_ms = (int32_t)ms;
    sp->p_tick = lv_tick_get();
    sp->p_da = true;

    /* passende Pakete bestätigen optimistische Tasten */
    if (p->s != S_AUS) opt_pruefen(&sp->o_s, p->s == S_PLAY ? 1 : 0);
    opt_pruefen(&sp->o_sh, p->sh);
    opt_pruefen(&sp->o_rp, p->rp);
    opt_pruefen(&sp->o_like, p->like);
    opt_pruefen(&sp->o_vol, p->vol);

    zeigen(sp);
    /* Cover: neu laden nur bei geändertem Hash, nur wenn sichtbar */
    cover_pruefen(&sp->cover, p->c, sp->cover_basis, sichtbar_wach(sp) && !s_v.ov);
    if (s_v.sp == sp) cover_pruefen(&s_v.cover, p->c, sp->cover_basis, ui_wach());
}

void ui_spotify_liste(void *h, const cJSON *liste)
{
    spotify_t *sp = h;
    if (!sp || !liste) return;
    const cJSON *e;
    sp->n_dev = 0;
    cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(liste, "dev")) {
        if (sp->n_dev >= MAX_DEV) break;
        strlcpy(sp->dev[sp->n_dev], str(e, "n"), LISTE_NAME);
        sp->dev_an[sp->n_dev] = zahl(e, "an", 0) != 0;
        sp->n_dev++;
    }
    sp->n_fav = 0;
    cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(liste, "fav")) {
        if (sp->n_fav >= MAX_FAV) break;
        strlcpy(sp->fav[sp->n_fav], str(e, "n"), LISTE_NAME);
        sp->n_fav++;
    }
    sp->liste_da = true;
    if (s_v.sp == sp && s_v.liste_art) liste_fuellen();
}

void ui_spotify_freigeben(void *h)
{
    spotify_t *sp = h;
    if (!sp) return;
    if (s_v.sp == sp) voll_schliessen();
    if (sp->box) {
        lv_obj_delete(sp->box);       /* -> box_geloescht: Timer, Klick-Callback, Zeiger */
    }
    if (sp->timer) {
        lv_timer_delete(sp->timer);
        sp->timer = NULL;
    }
    bild_ziel_freigeben(sp->cover.bz); /* Rückruf danach nie mehr */
    sp->cover.bz = NULL;
    heap_caps_free(sp);
}

/* ================================================================== Vollbild */

static void voll_fortschritt(void)
{
    spotify_t *sp = s_v.sp;
    if (!sp || !s_v.seek) return;
    int len = sp->p.len;
    if (len != s_v.len_alt) {
        s_v.len_alt = len;
        lv_slider_set_range(s_v.seek, 0, len > 0 ? len : 1);
        char t[16];
        zeit_text(t, sizeof(t), len);
        text_setzen(s_v.zeit_len, t);
    }
    /* beim Ziehen zeigt der Regler den Zielwert */
    if (lv_obj_has_state(s_v.seek, LV_STATE_PRESSED)) return;
    int pos = eff_s(sp) == S_AUS ? 0 : pos_ms(sp) / 1000;
    if (pos != s_v.pos_alt) {
        s_v.pos_alt = pos;
        lv_slider_set_value(s_v.seek, pos, LV_ANIM_OFF);
        char t[16];
        zeit_text(t, sizeof(t), pos);
        text_setzen(s_v.zeit_pos, t);
    }
}

static void voll_zeigen(void)
{
    spotify_t *sp = s_v.sp;
    if (!sp || !s_v.ov) return;
    int s = eff_s(sp);
    bool aus = s == S_AUS;
    char t[160];

    if (aus) {
        text_setzen(s_v.dev_lbl, "");
        text_setzen(s_v.titel, sp->p_da ? "Kein Gerät aktiv" : "Spotify");
    } else {
        snprintf(t, sizeof(t), "%s  %s", SYM_GERAET, sp->p.dev);
        text_setzen(s_v.dev_lbl, sp->p.dev[0] ? t : "");
        text_setzen(s_v.titel, sp->p.t);
    }
    bool err = sp->p.err[0] != 0;
    text_setzen(s_v.interpret, err ? sp->p.err : (aus ? "" : sp->p.a));
    if (err != s_v.err_an) {
        s_v.err_an = err;
        if (err) lv_obj_set_style_text_color(s_v.interpret, lv_color_hex(FARBE_ROT), 0);
        else     lv_obj_remove_local_style_prop(s_v.interpret, LV_STYLE_TEXT_COLOR, 0);
    }
    text_setzen(s_v.album, aus ? "" : sp->p.al);

    text_setzen(s_v.t_play, s == S_PLAY ? SYM_PAUSE : SYM_PLAY);
    gesperrt(s_v.t_play, aus || (sp->p.dis & (s == S_PLAY ? D_PAUSE : D_PLAY)));
    gesperrt(s_v.t_prev, aus || (sp->p.dis & D_PREV));
    gesperrt(s_v.t_next, aus || (sp->p.dis & D_NEXT));
    gesperrt(s_v.t_sh, aus || (sp->p.dis & D_SH));
    gesperrt(s_v.t_rp, aus || (sp->p.dis & D_RP));
    gesperrt(s_v.t_like, aus || sp->p.t[0] == 0);
    gesperrt(s_v.seek, aus || (sp->p.dis & D_SEEK) || sp->p.len <= 0);

    farbe_setzen(s_v.t_sh, eff_sh(sp) ? FARBE_GRUEN : 0xffffff);
    int rp = eff_rp(sp);
    farbe_setzen(s_v.t_rp, rp ? FARBE_GRUEN : 0xffffff);
    if (rp == 2) snprintf(t, sizeof(t), "%s1", SYM_RP);
    else         strlcpy(t, SYM_RP, sizeof(t));
    text_setzen(s_v.t_rp, t);
    farbe_setzen(s_v.t_like, eff_like(sp) == 1 ? FARBE_GRUEN : 0xffffff);

    bool vol = !aus && sp->p.vol_ok;
    gesperrt(s_v.vol, !vol);
    text_setzen(s_v.vol_sym, vol ? SYM_VOL : SYM_VOL_AUS);
    if (!lv_obj_has_state(s_v.vol, LV_STATE_PRESSED) && lv_slider_get_value(s_v.vol) != eff_vol(sp)) {
        lv_slider_set_value(s_v.vol, eff_vol(sp), LV_ANIM_OFF);
    }
    s_v.pos_alt = -1;   /* Position neu setzen (Paket/Taste) */
    voll_fortschritt();
}

static void voll_tick(lv_timer_t *t)
{
    (void)t;
    if (!s_v.sp || !s_v.ov) return;
    if (lv_display_get_inactive_time(NULL) >= VOLL_ZU_MS) {
        voll_schliessen();
        return;
    }
    if (!ui_wach()) return;
    voll_fortschritt();
    cover_pruefen(&s_v.cover, s_v.sp->p.c, s_v.sp->cover_basis, true);
}

static void voll_schliessen(void)
{
    if (s_v.tick) {
        lv_timer_delete(s_v.tick);
        s_v.tick = NULL;
    }
    if (s_v.cover.img) {
        lv_image_set_src(s_v.cover.img, NULL);   /* Puffer gleich weg */
    }
    s_v.cover.img = NULL;
    s_v.cover.sym = NULL;
    bild_ziel_freigeben(s_v.cover.bz);           /* nur das aktuelle Cover halten */
    s_v.cover.bz = NULL;
    if (s_v.ov) {
        lv_obj_t *o = s_v.ov;
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
        lv_obj_delete_async(o);                  /* evtl. aus dem eigenen Klick-Event heraus */
    }
    memset(&s_v, 0, sizeof(s_v));
}

static void ev_zu(lv_event_t *e)
{
    (void)e;
    voll_schliessen();
}

static void ev_sh(lv_event_t *e)
{
    (void)e;
    spotify_t *sp = s_v.sp;
    if (!sp || eff_s(sp) == S_AUS || (sp->p.dis & D_SH)) return;
    int neu = eff_sh(sp) ? 0 : 1;
    opt_setzen(&sp->o_sh, neu);
    senden(sp, "sh:%d", neu);
    voll_zeigen();
}

static void ev_rp(lv_event_t *e)
{
    (void)e;
    spotify_t *sp = s_v.sp;
    if (!sp || eff_s(sp) == S_AUS || (sp->p.dis & D_RP)) return;
    int neu = (eff_rp(sp) + 1) % 3;
    opt_setzen(&sp->o_rp, neu);
    senden(sp, "rp:%d", neu);
    voll_zeigen();
}

static void ev_like(lv_event_t *e)
{
    (void)e;
    spotify_t *sp = s_v.sp;
    if (!sp || eff_s(sp) == S_AUS) return;
    int neu = eff_like(sp) == 1 ? 0 : 1;
    opt_setzen(&sp->o_like, neu);
    senden(sp, "like:%d", neu);
    voll_zeigen();
}

static void ev_seek(lv_event_t *e)
{
    spotify_t *sp = s_v.sp;
    if (!sp) return;
    lv_obj_t *s = lv_event_get_target(e);
    int v = lv_slider_get_value(s);
    char t[16];
    zeit_text(t, sizeof(t), v);
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) {
        text_setzen(s_v.zeit_pos, t);   /* Zielzeit beim Ziehen */
        return;
    }
    /* LV_EVENT_RELEASED */
    if (eff_s(sp) == S_AUS || (sp->p.dis & D_SEEK)) return;
    sp->p_pos_ms = v * 1000;
    sp->p_tick = lv_tick_get();
    sp->o_pos_ms = sp->p_pos_ms;
    sp->o_tick = sp->p_tick;
    senden(sp, "seek:%d", v);
    s_v.pos_alt = -1;
    voll_fortschritt();
    kachel_fortschritt(sp);
}

static void ev_vol(lv_event_t *e)
{
    (void)e;
    spotify_t *sp = s_v.sp;
    if (!sp || eff_s(sp) == S_AUS || !sp->p.vol_ok) return;
    int v = lv_slider_get_value(s_v.vol);
    opt_setzen(&sp->o_vol, v);
    senden(sp, "vol:%d", v);
}

/* ------------------------------------------------------------------ Listen */

static void liste_zu(void)
{
    if (s_v.liste) {
        lv_obj_add_flag(s_v.liste, LV_OBJ_FLAG_HIDDEN);
    }
    s_v.liste_art = 0;
}

static void ev_liste_zu(lv_event_t *e)
{
    (void)e;
    liste_zu();
}

static void ev_eintrag(lv_event_t *e)
{
    spotify_t *sp = s_v.sp;
    if (!sp) return;
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    senden(sp, s_v.liste_art == 1 ? "dev:%d" : "fav:%d", i);
    liste_zu();
}

static void liste_zeile(const char *text, bool an, int index)
{
    const lv_font_t *f = s_v.f_liste;
    lv_obj_t *z = lv_obj_create(s_v.liste_inhalt);
    lv_obj_remove_style_all(z);
    lv_obj_set_size(z, lv_pct(100), zeile(f) * 2);
    lv_obj_set_style_bg_color(z, lv_color_hex(FARBE_FLAECHE), 0);
    lv_obj_set_style_bg_opa(z, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(z, lv_color_hex(FARBE_SPUR), LV_STATE_PRESSED);
    lv_obj_set_style_radius(z, 12, 0);
    lv_obj_set_style_pad_hor(z, zeile(f) / 2, 0);
    lv_obj_remove_flag(z, LV_OBJ_FLAG_SCROLLABLE);
    if (index >= 0) {
        lv_obj_add_flag(z, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(z, ev_eintrag, LV_EVENT_CLICKED, (void *)(intptr_t)index);
    } else {
        lv_obj_remove_flag(z, LV_OBJ_FLAG_CLICKABLE);
    }
    lv_obj_t *l = lv_label_create(z);
    lv_obj_set_style_text_font(l, f, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, lv_pct(100));
    char t[LISTE_NAME + 16];
    if (an) snprintf(t, sizeof(t), "%s  %s", SYM_HAKEN, text);
    else    strlcpy(t, text, sizeof(t));
    lv_label_set_text(l, t);
    if (an) lv_obj_set_style_text_color(l, lv_color_hex(FARBE_GRUEN), 0);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
}

static void liste_fuellen(void)
{
    spotify_t *sp = s_v.sp;
    if (!sp || !s_v.liste_inhalt) return;
    lv_obj_clean(s_v.liste_inhalt);
    text_setzen(s_v.liste_titel, s_v.liste_art == 1 ? "Gerät wählen" : "Favoriten");
    if (!sp->liste_da) {
        liste_zeile("Wird geladen …", false, -1);
        return;
    }
    int n = s_v.liste_art == 1 ? sp->n_dev : sp->n_fav;
    if (n == 0) {
        liste_zeile(s_v.liste_art == 1 ? "Keine Geräte gefunden" : "Keine Favoriten", false, -1);
        return;
    }
    for (int i = 0; i < n; i++) {
        if (s_v.liste_art == 1) liste_zeile(sp->dev[i], sp->dev_an[i], i);
        else                    liste_zeile(sp->fav[i], false, i);
    }
}

static void liste_oeffnen(int art)
{
    if (!s_v.liste) return;
    s_v.liste_art = art;
    lv_obj_remove_flag(s_v.liste, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_v.liste);
    liste_fuellen();
    lv_obj_scroll_to_y(s_v.liste_inhalt, 0, LV_ANIM_OFF);
}

static void ev_dev(lv_event_t *e)
{
    (void)e;
    liste_oeffnen(1);
}

static void ev_fav(lv_event_t *e)
{
    (void)e;
    liste_oeffnen(2);
}

static void liste_bauen(int32_t sw, int32_t sh, const lv_font_t *ft, const lv_font_t *fs)
{
    int32_t m = 24;
    s_v.liste = leer_neu(s_v.ov);
    lv_obj_set_size(s_v.liste, sw, sh);
    lv_obj_set_style_bg_color(s_v.liste, lv_color_hex(FARBE_VOLL_BG), 0);
    lv_obj_set_style_bg_opa(s_v.liste, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_v.liste, LV_OBJ_FLAG_CLICKABLE);     /* Klicks nicht durchlassen */
    lv_obj_add_flag(s_v.liste, LV_OBJ_FLAG_HIDDEN);

    s_v.liste_titel = label_neu(s_v.liste, ft, sw - 3 * m - zeile(fs), LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(s_v.liste_titel, m, m);
    lv_obj_t *zu = taste_neu(s_v.liste, SYM_ZU, fs, ev_liste_zu, NULL);
    lv_obj_align(zu, LV_ALIGN_TOP_RIGHT, -m, m);

    int32_t oben = m + (zeile(fs) > zeile(ft) ? zeile(fs) : zeile(ft)) + m / 2;
    s_v.liste_inhalt = lv_obj_create(s_v.liste);
    lv_obj_remove_style_all(s_v.liste_inhalt);
    lv_obj_set_size(s_v.liste_inhalt, sw - 2 * m, sh - oben - m);
    lv_obj_set_pos(s_v.liste_inhalt, m, oben);
    lv_obj_set_flex_flow(s_v.liste_inhalt, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_v.liste_inhalt, 10, 0);
    lv_obj_set_scroll_dir(s_v.liste_inhalt, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_v.liste_inhalt, LV_SCROLLBAR_MODE_OFF);
    /* klickbar, damit Ziehen in Lücken ebenfalls rollt */
    lv_obj_add_flag(s_v.liste_inhalt, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
}

/* ------------------------------------------------------------------ Vollbild aufbauen */

static lv_obj_t *zeile_neu(lv_obj_t *eltern, lv_flex_align_t haupt)
{
    lv_obj_t *z = leer_neu(eltern);
    lv_obj_set_size(z, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(z, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(z, haupt, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return z;
}

static void voll_oeffnen(spotify_t *sp)
{
    voll_schliessen();
    if (!sp) return;
    s_v.sp = sp;
    s_v.len_alt = -1;
    s_v.pos_alt = -1;

    int32_t sw = lv_display_get_horizontal_resolution(NULL);
    int32_t sh = lv_display_get_vertical_resolution(NULL);
    int32_t basis = sw < sh ? sw : sh;
    bool quer = sw > sh;
    const int32_t m = 24;

    const lv_font_t *f_titel = schrift_text(text_stufe(basis / 16));
    const lv_font_t *f_norm  = schrift_text(text_stufe(basis / 26));
    const lv_font_t *f_klein = schrift_text(text_stufe(basis / 34));
    const lv_font_t *f_sym   = schrift_symbol(sym_stufe(basis / 16));
    const lv_font_t *f_play  = schrift_symbol(sym_stufe(basis / 10));
    s_v.f_liste = f_norm;

    s_v.ov = lv_obj_create(lv_layer_top());
    lv_obj_t *ov = s_v.ov;
    lv_obj_remove_style_all(ov);
    lv_obj_set_size(ov, sw, sh);
    lv_obj_set_style_bg_color(ov, lv_color_hex(FARBE_VOLL_BG), 0);
    lv_obj_set_style_bg_opa(ov, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(ov, lv_color_hex(0xffffff), 0);
    lv_obj_add_flag(ov, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(ov, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *zu = taste_neu(ov, SYM_ZU, f_sym, ev_zu, NULL);
    lv_obj_align(zu, LV_ALIGN_TOP_RIGHT, -m, m);
    int32_t oben = m + zeile(f_sym);

    /* Cover */
    int32_t c = 0;
    if (sp->cover_basis[0]) {
        c = quer ? sh - 2 * m : (sh * 2) / 5;
        int32_t cmax = quer ? (sw * 9) / 20 : sw - 2 * m;
        if (c > cmax) c = cmax;
        c &= ~15;
        if (c < 64) c = 0;
    }
    int32_t px, py, pb, ph;   /* Infobereich */
    if (c) {
        lv_obj_t *cb = cover_flaeche(ov, &s_v.cover, c);
        if (quer) {
            lv_obj_set_pos(cb, m, (sh - c) / 2);
            px = 2 * m + c; py = oben; pb = sw - px - m; ph = sh - oben - m;
        } else {
            lv_obj_set_pos(cb, (sw - c) / 2, oben);
            px = m; py = oben + c + m; pb = sw - 2 * m; ph = sh - py - m;
        }
        s_v.cover.bz = bild_ziel_neu(cover_fertig, &s_v.cover);
    } else {
        px = m; py = oben; pb = sw - 2 * m; ph = sh - oben - m;
    }

    lv_obj_t *info = leer_neu(ov);
    lv_obj_set_pos(info, px, py);
    lv_obj_set_size(info, pb, ph);
    lv_obj_set_flex_flow(info, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(info, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(info, basis / 50, 0);
    /* zu wenig Platz (kleine Displays): Inhalt rollbar statt abgeschnitten */
    lv_obj_add_flag(info, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(info, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(info, LV_SCROLLBAR_MODE_OFF);

    s_v.dev_lbl = label_neu(info, f_klein, pb, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_style_text_color(s_v.dev_lbl, lv_color_hex(FARBE_GRUEN), 0);
    s_v.titel = label_neu(info, f_titel, pb, LV_TEXT_ALIGN_CENTER);
    s_v.interpret = label_neu(info, f_norm, pb, LV_TEXT_ALIGN_CENTER);
    s_v.album = label_neu(info, f_klein, pb, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_style_text_color(s_v.album, lv_color_hex(FARBE_LEISE), 0);

    /* Fortschritt (Ziehen -> seek) */
    s_v.seek = regler_neu(info, 8);
    lv_obj_set_width(s_v.seek, pb - 24);
    lv_obj_set_style_margin_top(s_v.seek, basis / 50, 0);
    lv_obj_add_event_cb(s_v.seek, ev_seek, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_v.seek, ev_seek, LV_EVENT_RELEASED, NULL);
    lv_obj_t *zr = zeile_neu(info, LV_FLEX_ALIGN_SPACE_BETWEEN);
    s_v.zeit_pos = lv_label_create(zr);
    s_v.zeit_len = lv_label_create(zr);
    lv_obj_set_style_text_font(s_v.zeit_pos, f_klein, 0);
    lv_obj_set_style_text_font(s_v.zeit_len, f_klein, 0);
    lv_obj_set_style_text_color(s_v.zeit_pos, lv_color_hex(FARBE_LEISE), 0);
    lv_obj_set_style_text_color(s_v.zeit_len, lv_color_hex(FARBE_LEISE), 0);
    lv_label_set_text(s_v.zeit_pos, "0:00");
    lv_label_set_text(s_v.zeit_len, "0:00");

    /* Tasten */
    lv_obj_t *tr = zeile_neu(info, LV_FLEX_ALIGN_SPACE_EVENLY);
    s_v.t_sh   = taste_neu(tr, SYM_SH, f_sym, ev_sh, NULL);
    s_v.t_prev = taste_neu(tr, SYM_PREV, f_sym, ev_prev, sp);
    s_v.t_play = taste_neu(tr, SYM_PLAY, f_play, ev_play, sp);
    s_v.t_next = taste_neu(tr, SYM_NEXT, f_sym, ev_next, sp);
    s_v.t_rp   = taste_neu(tr, SYM_RP, f_sym, ev_rp, NULL);

    /* Herz + Lautstärke */
    lv_obj_t *vr = zeile_neu(info, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_column(vr, basis / 30, 0);
    s_v.t_like = taste_neu(vr, SYM_HERZ, f_sym, ev_like, NULL);
    s_v.vol_sym = lv_label_create(vr);
    lv_obj_set_style_text_font(s_v.vol_sym, f_norm, 0);
    lv_label_set_text(s_v.vol_sym, SYM_VOL);
    s_v.vol = regler_neu(vr, 8);
    lv_obj_set_flex_grow(s_v.vol, 1);
    lv_obj_set_style_margin_right(s_v.vol, 12, 0);
    lv_slider_set_range(s_v.vol, 0, 100);
    lv_obj_add_event_cb(s_v.vol, ev_vol, LV_EVENT_RELEASED, NULL);

    /* Gerät / Favoriten */
    lv_obj_t *kr = zeile_neu(info, LV_FLEX_ALIGN_SPACE_EVENLY);
    char t[48];
    snprintf(t, sizeof(t), "%s  Gerät", SYM_GERAET);
    s_v.k_dev = knopf_neu(kr, t, f_norm, ev_dev, NULL);
    snprintf(t, sizeof(t), "%s  Favoriten", SYM_LISTE);
    s_v.k_fav = knopf_neu(kr, t, f_norm, ev_fav, NULL);

    liste_bauen(sw, sh, f_titel, f_sym);

    voll_zeigen();
    cover_pruefen(&s_v.cover, sp->p.c, sp->cover_basis, true);
    s_v.tick = lv_timer_create(voll_tick, 500, NULL);

    /* Listen anfordern (Antwort auf spotify/<id>/liste) */
    sp->liste_da = false;
    mqtt_aktion(sp->id, "liste");
}
