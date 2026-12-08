/*
 * ui_energie.c – Energie-Kacheln
 *
 *  - Typ "energie": Energiefluss mit Kreisen je Rolle (PV, Netz, Haus in der Mitte,
 *    Akku mit SoC, Gas, Wasser, CO2-neutral), Linien zum Haus, laufenden Punkten
 *    (Modus "leistung") und anteiligem Ring um das Haus (Feld "r").
 *    Modus "tag" zeigt Tagessummen (kWh/m3), Linien ohne Punkte. Der Modus kommt
 *    aus dem Paket (Feld "modus"); Antippen behandelt ui.c (aktion an Symcon).
 *  - Typ "balken": 24 Stundenbalken des Tages, gestapelt (Strom) oder einfach,
 *    Achse 0/6/12/18 Uhr, Plakette mit Tagessumme oben rechts.
 *
 * Formate: docs/energie-kacheln.md 2.2 / 3.1, Schnittstelle: docs/schnittstelle-kacheln-2.md 7.
 *
 * Alle Funktionen laufen im LVGL-Kontext (Display-Lock gehalten).
 *
 * Lebensdauer: Die Kachel-Objekte gehoeren LVGL. Wird die Kachel von aussen
 * geloescht (lv_obj_clean der Seite), merkt das LV_EVENT_DELETE der Wurzel und
 * setzt alle Objektzeiger ungueltig; ui_energie_freigeben() gibt danach nur noch
 * den Speicher frei. Umgekehrt loescht ui_energie_freigeben() die Objekte selbst,
 * wenn sie noch leben. Beide Reihenfolgen sind also erlaubt.
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "ui_energie.h"
#include "schrift.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "ui_energie";

/* ------------------------------------------------------------------ Farben */

#define FARBE_TEXT_HELL   0xe8eaed
#define FARBE_TEXT_DUNKEL 0x1a1a1a
#define FARBE_RING_GRUND  0x3a414b   /* dunkler Hintergrundring um das Haus */
#define FARBE_PLAKETTE    0x3a414b   /* Plakette der Strom-Balken */

/* Standardfarben der Rollen (energie-kacheln.md 3.1) */
#define FARBE_PV      0xf2b33d
#define FARBE_NETZ    0x3b82f6
#define FARBE_AKKU    0x2dd4bf
#define FARBE_EINSP   0xa855f7
#define FARBE_LADEN   0xf472b6
#define FARBE_GAS     0x7f1d3a
#define FARBE_WASSER  0x7dd3fc
#define FARBE_HAUS    0xe8eaed
#define FARBE_CO2     0x22c55e

/* Schriftstufen (wenige feste Groessen, jede Groesse kostet Speicher; gleiche Stufen wie ui.c) */
static const int TEXT_STUFEN[]   = {44, 40, 36, 32, 28, 24, 22, 20, 18, 16, 14};
static const int SYMBOL_STUFEN[] = {72, 60, 44, 30, 22};

#define ANZ(a) ((int)(sizeof(a) / sizeof((a)[0])))

/* ------------------------------------------------------------------ Datentypen */

typedef enum { ART_ENERGIE, ART_BALKEN } art_t;

/* Kreise der Energie-Kachel; Lage im Raster 3 x 3 (energie-kacheln.md 5.3) */
enum { K_CO2, K_PV, K_GAS, K_HAUS, K_NETZ, K_WASSER, K_AKKU, K_ANZ };
static const uint8_t KREIS_SPALTE[K_ANZ] = {0, 2, 0, 1, 2, 0, 2};
static const uint8_t KREIS_ZEILE[K_ANZ]  = {0, 0, 1, 1, 1, 2, 2};

/* Felder der Energie-Pakete (beide Modi in einer Tabelle) */
enum { F_PV, F_NETZ, F_AKKU, F_SOC, F_HAUS, F_GAS, F_WASSER, F_CO2,
       F_BEZUG, F_EINSP, F_LADEN, F_ENTL, F_ANZ };
static const char *const FELD_NAME[F_ANZ] = {
    "pv", "netz", "akku", "soc", "haus", "gas", "wasser", "co2",
    "bezug", "einsp", "laden", "entl"};

typedef struct {
    bool     gueltig;      /* mindestens ein Paket dieses Modus empfangen */
    uint32_t da;           /* Bitmaske: Feld vorhanden */
    int32_t  v[F_ANZ];
    bool     r_da;
    int32_t  r[3];         /* Ring-Anteile Haus: Netz, PV, Akku */
} werte_t;

typedef struct {
    lv_obj_t *kreis, *sym, *wert, *wert2;
    uint32_t  farbe;
    bool      konfiguriert;    /* Rolle in config.energie.rollen */
    bool      sichtbar;
    int32_t   x, y, rad;       /* Mittelpunkt (relativ zur Wurzel), Radius */
} kreis_t;

/* Linie Quelle <-> Haus mit laufenden Punkten */
typedef struct {
    bool     aktiv;            /* Linie wird gezeichnet */
    int32_t  p;                /* Leistung; > 0 = zum Haus, < 0 = vom Haus weg, 0 = keine Punkte */
    uint32_t farbe;            /* Farbe von Linie und Punkten */
    float    ph;               /* Phase der Punkte in px */
    int32_t  x1, y1, x2, y2;   /* Quelle -> Haus, relativ zur Wurzel */
} fluss_t;

#define STUNDEN 24
enum { B_BEZUG, B_PV, B_ENTL, B_EINSP, B_LADEN, B_ANZ };
static const char *const BALKEN_FELD[B_ANZ] = {"bezug", "pv", "entl", "einsp", "laden"};
static const char *const BALKEN_ROLLE[B_ANZ] = {"netz_bezug", "pv", "akku_entladen", "netz_einsp", "akku_laden"};
static const uint32_t BALKEN_STANDARD[B_ANZ] = {FARBE_NETZ, FARBE_PV, FARBE_AKKU, FARBE_EINSP, FARBE_LADEN};

typedef struct energie_s energie_t;
struct energie_s {
    art_t      art;
    lv_obj_t  *wurzel;         /* NULL, sobald LVGL die Objekte geloescht hat */
    lv_obj_t  *titel;
    lv_obj_t  *modus_lbl;
    energie_t *naechster;      /* Liste aller Energie-Kacheln (gemeinsamer Timer) */
    const lv_font_t *klein;    /* Schrift fuer Titel, Modus, Achse */

    /* ---- energie ---- */
    kreis_t    k[K_ANZ];
    lv_obj_t  *ring_grund, *ring[3];
    uint32_t   farbe_einsp, farbe_laden;
    bool       tag;            /* aktueller Modus (aus paket.modus): false = leistung, true = tag */
    werte_t    w_leistung, w_tag;
    fluss_t    fl[K_ANZ];
    int32_t    punkt_r, punkt_abstand, linie_b;
    int32_t    wert_px, wert2_px;
    float      tempo_skala;

    /* ---- balken ---- */
    lv_obj_t  *plakette, *plakette_lbl;
    lv_obj_t  *achse[4];
    bool       b_gueltig, b_einfach, b_m3;
    int        b_n;            /* Stunden mit Daten (bis einschliesslich laufender) */
    int32_t    b_reihe[B_ANZ][STUNDEN];
    int32_t    b_w[STUNDEN];
    int32_t    b_sum;
    bool       b_sum_da;
    uint32_t   b_farbe[B_ANZ];
    uint32_t   b_farbe_einfach;
    int32_t    px, py, pb, ph; /* Zeichenflaeche der Balken (relativ zur Wurzel) */
};

static energie_t  *s_liste;   /* alle lebenden Energie-Kacheln */
static lv_timer_t *s_timer;   /* ein gemeinsamer Timer fuer die laufenden Punkte */
static uint32_t    s_letzter_tick;
static uint32_t    s_takt;    /* aktuelle Periode des Timers */

#define TAKT_LAUF_MS  33      /* ca. 30 fps, solange Punkte laufen */
#define TAKT_RUHE_MS  250     /* nur Sichtbarkeit pruefen */

/* ------------------------------------------------------------------ Hilfen */

static lv_color_t text_farbe_fuer(uint32_t hintergrund)
{
    uint32_t r = (hintergrund >> 16) & 0xff, g = (hintergrund >> 8) & 0xff, b = hintergrund & 0xff;
    return lv_color_hex((r * 299 + g * 587 + b * 114) / 1000 > 150 ? FARBE_TEXT_DUNKEL : FARBE_TEXT_HELL);
}

/* dunkle Rollenfarben (z. B. Gas) fuer Symbole/Linien auf dunklem Grund aufhellen */
static lv_color_t sichtbare_farbe(uint32_t f)
{
    uint32_t r = (f >> 16) & 0xff, g = (f >> 8) & 0xff, b = f & 0xff;
    lv_color_t c = lv_color_hex(f);
    return (r * 299 + g * 587 + b * 114) / 1000 < 90 ? lv_color_lighten(c, LV_OPA_40) : c;
}

/* Farbe aus config: Zahl 0xRRGGBB, -1 = Standard; auch "#rrggbb" wird verstanden */
static uint32_t farbe_aus(const cJSON *o, const char *name, uint32_t standard)
{
    const cJSON *f = cJSON_GetObjectItem(o, name);
    if (cJSON_IsNumber(f) && f->valuedouble >= 0 && f->valuedouble <= 0xffffff) {
        return (uint32_t)f->valuedouble;
    }
    if (cJSON_IsString(f) && f->valuestring[0] == '#') {
        return (uint32_t)strtoul(f->valuestring + 1, NULL, 16) & 0xffffff;
    }
    return standard;
}

/* Ganzzahl aus JSON (auch als Gleitkommazahl geliefert), begrenzt */
static bool ganzzahl(const cJSON *z, int32_t *aus)
{
    if (!cJSON_IsNumber(z)) {
        return false;
    }
    double d = z->valuedouble;
    if (d > 2000000000.0) {
        d = 2000000000.0;
    } else if (d < -2000000000.0) {
        d = -2000000000.0;
    }
    *aus = (int32_t)lround(d);
    return true;
}

static const char *text_aus(const cJSON *o, const char *name)
{
    const cJSON *t = cJSON_GetObjectItem(o, name);
    return cJSON_IsString(t) ? t->valuestring : "";
}

/* groesste Stufe <= px */
static int stufe(const int *stufen, int anzahl, int px)
{
    for (int i = 0; i < anzahl; i++) {
        if (stufen[i] <= px) {
            return stufen[i];
        }
    }
    return stufen[anzahl - 1];
}

/* Text setzen und Schrift so gross wie moeglich (hoechstens max_px), passend zur Breite */
static void label_setzen(lv_obj_t *l, const char *t, int max_px, int32_t breite)
{
    if (!l) {
        return;
    }
    const lv_font_t *wahl = NULL;
    for (int i = 0; i < ANZ(TEXT_STUFEN) && !wahl; i++) {
        if (TEXT_STUFEN[i] > max_px) {
            continue;
        }
        const lv_font_t *f = schrift_text(TEXT_STUFEN[i]);
        lv_point_t g;
        lv_text_get_size(&g, t, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (g.x <= breite) {
            wahl = f;
        }
    }
    if (!wahl) {
        wahl = schrift_text(TEXT_STUFEN[ANZ(TEXT_STUFEN) - 1]);
    }
    if (lv_obj_get_style_text_font(l, 0) != wahl) {
        lv_obj_set_style_text_font(l, wahl, 0);
    }
    if (strcmp(lv_label_get_text(l), t) != 0) {
        lv_label_set_text(l, t);
    }
}

static lv_obj_t *label_neu(lv_obj_t *eltern)
{
    lv_obj_t *l = lv_label_create(eltern);
    lv_label_set_text(l, "");
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    return l;
}

/* ------------------------------------------------------------------ Zahlenformat (2.2) */

/* Leistung in W: "850 W", "1,25 kW", ab 10 kW eine Nachkommastelle */
static void fmt_w(char *b, size_t n, int32_t w)
{
    const char *vz = w < 0 ? "-" : "";
    uint32_t a = (uint32_t)(w < 0 ? -(int64_t)w : w);
    if (a < 1000) {
        snprintf(b, n, "%s%u W", vz, (unsigned)a);
    } else if (a < 10000) {
        uint32_t c = (a + 5) / 10;
        snprintf(b, n, "%s%u,%02u kW", vz, (unsigned)(c / 100), (unsigned)(c % 100));
    } else {
        uint32_t c = (a + 50) / 100;
        snprintf(b, n, "%s%u,%u kW", vz, (unsigned)(c / 10), (unsigned)(c % 10));
    }
}

/* Energie in Wh: "23,4 kWh", ab 100 kWh ohne Nachkommastelle */
static void fmt_wh(char *b, size_t n, int32_t wh)
{
    const char *vz = wh < 0 ? "-" : "";
    uint32_t a = (uint32_t)(wh < 0 ? -(int64_t)wh : wh);
    if (a < 100000) {
        uint32_t c = (a + 50) / 100;
        snprintf(b, n, "%s%u,%u kWh", vz, (unsigned)(c / 10), (unsigned)(c % 10));
    } else {
        snprintf(b, n, "%s%u kWh", vz, (unsigned)((a + 500) / 1000));
    }
}

/* Volumen in Litern als m3: "0,41 m³", ab 10 m³ eine Nachkommastelle */
static void fmt_m3(char *b, size_t n, int32_t l)
{
    const char *vz = l < 0 ? "-" : "";
    uint32_t a = (uint32_t)(l < 0 ? -(int64_t)l : l);
    if (a < 10000) {
        uint32_t c = (a + 5) / 10;
        snprintf(b, n, "%s%u,%02u m\xC2\xB3", vz, (unsigned)(c / 100), (unsigned)(c % 100));
    } else {
        uint32_t c = (a + 50) / 100;
        snprintf(b, n, "%s%u,%u m\xC2\xB3", vz, (unsigned)(c / 10), (unsigned)(c % 10));
    }
}

/* ------------------------------------------------------------------ Liste / Timer */

static void liste_entfernen(energie_t *e)
{
    for (energie_t **p = &s_liste; *p; p = &(*p)->naechster) {
        if (*p == e) {
            *p = e->naechster;
            break;
        }
    }
    e->naechster = NULL;
    if (!s_liste && s_timer) {
        lv_timer_delete(s_timer);
        s_timer = NULL;
    }
}

static bool kachel_sichtbar(const energie_t *e)
{
    return e->wurzel && lv_obj_get_screen(e->wurzel) == lv_screen_active() && lv_obj_is_visible(e->wurzel);
}

/* Geschwindigkeit der Punkte in px/s: logarithmisch, damit 50 W und 5 kW unterscheidbar bleiben */
static float tempo(int32_t p)
{
    float a = fabsf((float)p);
    if (a < 10.0f) {
        a = 10.0f;
    }
    float v = 18.0f + 90.0f * (log10f(a) - 1.0f) / 3.0f;
    return v < 18.0f ? 18.0f : (v > 120.0f ? 120.0f : v);
}

/* Bereich einer Linie (absolut) ungueltig machen, damit nur die Punkte neu gezeichnet werden */
static void linie_invalidieren(energie_t *e, const fluss_t *f)
{
    lv_area_t k;
    lv_obj_get_coords(e->wurzel, &k);
    int32_t r = e->punkt_r + 2;
    lv_area_t a = {
        .x1 = k.x1 + LV_MIN(f->x1, f->x2) - r, .y1 = k.y1 + LV_MIN(f->y1, f->y2) - r,
        .x2 = k.x1 + LV_MAX(f->x1, f->x2) + r, .y2 = k.y1 + LV_MAX(f->y1, f->y2) + r,
    };
    lv_obj_invalidate_area(e->wurzel, &a);
}

static void timer_cb(lv_timer_t *t)
{
    uint32_t jetzt = lv_tick_get();
    uint32_t dt = lv_tick_diff(jetzt, s_letzter_tick);
    s_letzter_tick = jetzt;
    if (dt > 100) {
        dt = 100;   /* nach Pause nicht springen */
    }
    bool laeuft = false;
    for (energie_t *e = s_liste; e; e = e->naechster) {
        if (e->art != ART_ENERGIE || e->tag || !kachel_sichtbar(e) || e->punkt_abstand <= 0) {
            continue;
        }
        for (int i = 0; i < K_ANZ; i++) {
            fluss_t *f = &e->fl[i];
            if (!f->aktiv || f->p == 0) {
                continue;
            }
            f->ph += tempo(f->p) * e->tempo_skala * (float)dt / 1000.0f;
            f->ph = fmodf(f->ph, (float)e->punkt_abstand);
            linie_invalidieren(e, f);
            laeuft = true;
        }
    }
    uint32_t takt = laeuft ? TAKT_LAUF_MS : TAKT_RUHE_MS;
    if (s_takt != takt) {
        s_takt = takt;
        lv_timer_set_period(t, takt);
    }
}

static void liste_eintragen(energie_t *e)
{
    e->naechster = s_liste;
    s_liste = e;
    if (!s_timer) {
        s_letzter_tick = lv_tick_get();
        s_takt = TAKT_RUHE_MS;
        s_timer = lv_timer_create(timer_cb, TAKT_RUHE_MS, NULL);
    }
}

/* ------------------------------------------------------------------ Energie: Darstellung */

static const werte_t *aktuelle_werte(const energie_t *e)
{
    return e->tag ? &e->w_tag : &e->w_leistung;
}

static bool hat(const werte_t *w, int f)
{
    return w->gueltig && (w->da & (1u << f));
}

/* Rolle aus config -> Kreis (-1 = keine Kreis-Rolle) */
static int kreis_fuer_rolle(const char *r)
{
    if (!strcmp(r, "pv")) return K_PV;
    if (!strncmp(r, "netz", 4)) return K_NETZ;
    if (!strncmp(r, "akku", 4)) return K_AKKU;
    if (!strcmp(r, "haus")) return K_HAUS;
    if (!strcmp(r, "gas")) return K_GAS;
    if (!strcmp(r, "wasser")) return K_WASSER;
    if (!strcmp(r, "co2")) return K_CO2;
    return -1;
}

static const char *const KREIS_SYMBOL[K_ANZ] = {
    "leaf", "solar-panel", "fire", "house", "tower-broadcast", "droplet", "battery-half"};
static const uint32_t KREIS_FARBE[K_ANZ] = {
    FARBE_CO2, FARBE_PV, FARBE_GAS, FARBE_HAUS, FARBE_NETZ, FARBE_WASSER, FARBE_AKKU};

static const char *akku_symbol(int32_t soc)
{
    if (soc >= 88) return "battery-full";
    if (soc >= 63) return "battery-three-quarters";
    if (soc >= 38) return "battery-half";
    if (soc >= 13) return "battery-quarter";
    return "battery-empty";
}

/* zwei Zeilen fuer Netz/Akku im Modus "tag": Pfeil ab = zum Haus geliefert, Pfeil auf = vom Haus weg */
static void pfeil_wert(char *b, size_t n, const char *pfeil, int32_t wh)
{
    char sym[5] = "", z[24];
    schrift_symbol_utf8(pfeil, sym);
    fmt_wh(z, sizeof(z), wh);
    snprintf(b, n, "%s %s", sym, z);
}

static void ring_setzen(energie_t *e, const werte_t *w)
{
    if (!e->ring[0]) {
        return;
    }
    int64_t summe = 0;
    int32_t r[3] = {0, 0, 0};
    if (w->gueltig && w->r_da) {
        for (int i = 0; i < 3; i++) {
            r[i] = w->r[i] > 0 ? w->r[i] : 0;
            summe += r[i];
        }
    }
    int32_t start = 0;
    int64_t kum = 0;
    for (int i = 0; i < 3; i++) {
        kum += r[i];
        int32_t ende = summe > 0 ? (int32_t)(kum * 360 / summe) : 0;
        if (summe > 0 && ende > start) {
            lv_arc_set_angles(e->ring[i], start, ende);
            lv_obj_remove_flag(e->ring[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(e->ring[i], LV_OBJ_FLAG_HIDDEN);
        }
        start = ende;
    }
}

static void kreis_texte(energie_t *e, int i, const char *t1, const char *t2)
{
    kreis_t *k = &e->k[i];
    int32_t breite = k->rad * 2 * 86 / 100;
    label_setzen(k->wert, t1, e->wert_px, breite);
    if (t2 && t2[0]) {
        label_setzen(k->wert2, t2, e->wert2_px, breite);
        lv_obj_remove_flag(k->wert2, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(k->wert2, LV_OBJ_FLAG_HIDDEN);
    }
}

static void energie_darstellen(energie_t *e)
{
    if (!e->wurzel) {
        return;
    }
    const werte_t *w = aktuelle_werte(e);
    bool tag = e->tag;
    char t1[40], t2[40];

    if (e->modus_lbl) {
        const char *mt = tag ? "Heute" : "Leistung";
        if (strcmp(lv_label_get_text(e->modus_lbl), mt) != 0) {
            lv_label_set_text(e->modus_lbl, mt);
        }
    }

    for (int i = 0; i < K_ANZ; i++) {
        kreis_t *k = &e->k[i];
        bool da;
        switch (i) {
        case K_HAUS:   da = true; break;
        case K_PV:     da = hat(w, F_PV); break;
        case K_NETZ:   da = tag ? (hat(w, F_BEZUG) || hat(w, F_EINSP)) : hat(w, F_NETZ); break;
        case K_AKKU:   da = tag ? (hat(w, F_LADEN) || hat(w, F_ENTL)) : (hat(w, F_AKKU) || hat(w, F_SOC)); break;
        case K_GAS:    da = hat(w, F_GAS); break;
        case K_WASSER: da = hat(w, F_WASSER); break;
        default:       da = hat(w, F_CO2); break;
        }
        /* Gas/Wasser haben selten Momentanwerte: im Modus "leistung" nur mit Wert zeigen */
        bool zeigen = da || (k->konfiguriert && !(!tag && (i == K_GAS || i == K_WASSER)));
        k->sichtbar = zeigen;
        if (!k->kreis) {
            continue;
        }
        if (zeigen) {
            lv_obj_remove_flag(k->kreis, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(k->kreis, LV_OBJ_FLAG_HIDDEN);
            continue;
        }

        t2[0] = 0;
        strcpy(t1, "--");
        switch (i) {
        case K_PV:
            if (hat(w, F_PV)) {
                tag ? fmt_wh(t1, sizeof(t1), w->v[F_PV]) : fmt_w(t1, sizeof(t1), w->v[F_PV]);
            }
            break;
        case K_HAUS:
            if (hat(w, F_HAUS)) {
                tag ? fmt_wh(t1, sizeof(t1), w->v[F_HAUS]) : fmt_w(t1, sizeof(t1), w->v[F_HAUS]);
            }
            break;
        case K_NETZ:
            if (tag) {
                if (hat(w, F_BEZUG)) pfeil_wert(t1, sizeof(t1), "arrow-down", w->v[F_BEZUG]);
                if (hat(w, F_EINSP)) pfeil_wert(t2, sizeof(t2), "arrow-up", w->v[F_EINSP]);
            } else if (hat(w, F_NETZ)) {
                fmt_w(t1, sizeof(t1), w->v[F_NETZ]);
            }
            break;
        case K_AKKU:
            if (tag) {
                if (hat(w, F_ENTL)) pfeil_wert(t1, sizeof(t1), "arrow-down", w->v[F_ENTL]);
                if (hat(w, F_LADEN)) pfeil_wert(t2, sizeof(t2), "arrow-up", w->v[F_LADEN]);
            } else {
                if (hat(w, F_AKKU)) fmt_w(t1, sizeof(t1), w->v[F_AKKU]);
                if (hat(w, F_SOC)) snprintf(t2, sizeof(t2), "%d %%", (int)w->v[F_SOC]);
            }
            break;
        case K_GAS:
            if (hat(w, F_GAS)) {
                tag ? fmt_m3(t1, sizeof(t1), w->v[F_GAS]) : fmt_w(t1, sizeof(t1), w->v[F_GAS]);
            }
            break;
        case K_WASSER:
            if (hat(w, F_WASSER)) {
                if (tag) {
                    fmt_m3(t1, sizeof(t1), w->v[F_WASSER]);
                } else {
                    snprintf(t1, sizeof(t1), "%d l/h", (int)w->v[F_WASSER]);
                }
            }
            break;
        default:
            if (hat(w, F_CO2)) snprintf(t1, sizeof(t1), "%d %%", (int)w->v[F_CO2]);
            break;
        }
        kreis_texte(e, i, t1, t2);

        if (i == K_AKKU) {
            /* Akku-Symbol nach Ladestand (SoC kommt nur im Modus "leistung") */
            char sym[5];
            const char *name = hat(&e->w_leistung, F_SOC) ? akku_symbol(e->w_leistung.v[F_SOC]) : "battery-half";
            if (schrift_symbol_utf8(name, sym) && strcmp(lv_label_get_text(k->sym), sym) != 0) {
                lv_label_set_text(k->sym, sym);
            }
        }
    }

    ring_setzen(e, w);

    /* Linien und Punkte: Leistung > 0 = Richtung Haus */
    static const int8_t FELD_FUER_KREIS[K_ANZ] = {-1, F_PV, F_GAS, -1, F_NETZ, F_WASSER, F_AKKU};
    for (int i = 0; i < K_ANZ; i++) {
        fluss_t *f = &e->fl[i];
        if (i == K_HAUS || i == K_CO2) {
            f->aktiv = false;
            continue;
        }
        f->aktiv = e->k[i].sichtbar;
        int fi = FELD_FUER_KREIS[i];
        f->p = (!tag && hat(w, fi)) ? w->v[fi] : 0;
        f->farbe = e->k[i].farbe;
        if (i == K_NETZ && f->p < 0) {
            f->farbe = e->farbe_einsp;
        } else if (i == K_AKKU && f->p < 0) {
            f->farbe = e->farbe_laden;
        }
    }
    lv_obj_invalidate(e->wurzel);
    if (s_timer && !tag) {
        lv_timer_ready(s_timer);   /* Punkte sofort anstossen */
    }
}

/* Lage aller Teile aus der aktuellen Groesse der Wurzel */
static void energie_layout(energie_t *e)
{
    int32_t W = lv_obj_get_width(e->wurzel);
    int32_t H = lv_obj_get_height(e->wurzel);
    if (W <= 0 || H <= 0) {
        return;
    }
    int32_t m = LV_MIN(W, H);
    int klein_px = stufe(TEXT_STUFEN, ANZ(TEXT_STUFEN), LV_CLAMP(14, m / 16, 24));
    e->klein = schrift_text(klein_px);
    int32_t kopf = lv_font_get_line_height(e->klein) + 2;

    if (e->titel) {
        lv_obj_set_style_text_font(e->titel, e->klein, 0);
        lv_obj_set_width(e->titel, W * 6 / 10);
        lv_obj_align(e->titel, LV_ALIGN_TOP_LEFT, 0, 0);
    }
    if (e->modus_lbl) {
        lv_obj_set_style_text_font(e->modus_lbl, e->klein, 0);
        lv_obj_align(e->modus_lbl, LV_ALIGN_TOP_RIGHT, 0, 0);
    }

    int32_t y0 = kopf, gh = H - kopf;
    int32_t zb = W / 3, zh = gh / 3;
    int32_t d = LV_MIN(zb, zh);
    if (d < 20) {
        d = 20;
    }
    int32_t rad = d * 40 / 100;
    int32_t ring_b = LV_MAX(3, d / 18);
    int32_t haus_rad = d / 2 - ring_b - 3;

    int sym_px = stufe(SYMBOL_STUFEN, ANZ(SYMBOL_STUFEN), rad * 55 / 100);
    e->wert_px = stufe(TEXT_STUFEN, ANZ(TEXT_STUFEN), rad * 38 / 100);
    e->wert2_px = stufe(TEXT_STUFEN, ANZ(TEXT_STUFEN), rad * 30 / 100);
    e->punkt_r = LV_MAX(3, d / 25);
    e->punkt_abstand = LV_MAX(16, d * 30 / 100);
    e->linie_b = LV_MAX(2, d / 35);
    e->tempo_skala = (float)e->punkt_abstand / 28.0f;
    int32_t rand = LV_MAX(2, d / 32);

    for (int i = 0; i < K_ANZ; i++) {
        kreis_t *k = &e->k[i];
        k->x = zb * KREIS_SPALTE[i] + zb / 2;
        k->y = y0 + zh * KREIS_ZEILE[i] + zh / 2;
        k->rad = (i == K_HAUS) ? haus_rad : rad;
        if (!k->kreis) {
            continue;
        }
        lv_obj_set_size(k->kreis, k->rad * 2, k->rad * 2);
        lv_obj_set_pos(k->kreis, k->x - k->rad, k->y - k->rad);
        lv_obj_set_style_border_width(k->kreis, rand, 0);
        lv_obj_set_style_text_font(k->sym, schrift_symbol(i == K_HAUS ? stufe(SYMBOL_STUFEN, ANZ(SYMBOL_STUFEN), haus_rad * 55 / 100) : sym_px), 0);
    }

    /* Ring um das Haus */
    int32_t ring_rad = haus_rad + 2 + ring_b;
    lv_obj_t *ringe[4] = {e->ring_grund, e->ring[0], e->ring[1], e->ring[2]};
    for (int i = 0; i < 4; i++) {
        if (!ringe[i]) {
            continue;
        }
        lv_obj_set_size(ringe[i], ring_rad * 2, ring_rad * 2);
        lv_obj_set_pos(ringe[i], e->k[K_HAUS].x - ring_rad, e->k[K_HAUS].y - ring_rad);
        lv_obj_set_style_arc_width(ringe[i], ring_b, LV_PART_MAIN);
        lv_obj_set_style_arc_width(ringe[i], ring_b, LV_PART_INDICATOR);
    }

    /* Linien von Kreisrand zu Kreisrand (Haus: ausserhalb des Rings) */
    const kreis_t *h = &e->k[K_HAUS];
    for (int i = 0; i < K_ANZ; i++) {
        fluss_t *f = &e->fl[i];
        const kreis_t *k = &e->k[i];
        float dx = (float)(h->x - k->x), dy = (float)(h->y - k->y);
        float l = sqrtf(dx * dx + dy * dy);
        if (i == K_HAUS || l < 1.0f) {
            f->x1 = f->x2 = k->x;
            f->y1 = f->y2 = k->y;
            continue;
        }
        float a = (float)(k->rad + 3), b = (float)(ring_rad + 3);
        f->x1 = k->x + (int32_t)lroundf(dx * a / l);
        f->y1 = k->y + (int32_t)lroundf(dy * a / l);
        f->x2 = h->x - (int32_t)lroundf(dx * b / l);
        f->y2 = h->y - (int32_t)lroundf(dy * b / l);
    }
    energie_darstellen(e);
}

/* Linien (unter den Kreisen) */
static void energie_zeichnen_main(lv_event_t *ev)
{
    energie_t *e = lv_event_get_user_data(ev);
    if (!e->wurzel) {
        return;
    }
    lv_layer_t *layer = lv_event_get_layer(ev);
    lv_area_t k;
    lv_obj_get_coords(e->wurzel, &k);
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.width = e->linie_b;
    d.opa = LV_OPA_40;
    d.round_start = 1;
    d.round_end = 1;
    for (int i = 0; i < K_ANZ; i++) {
        const fluss_t *f = &e->fl[i];
        if (!f->aktiv || (f->x1 == f->x2 && f->y1 == f->y2)) {
            continue;
        }
        d.color = sichtbare_farbe(e->k[i].farbe);
        d.p1.x = k.x1 + f->x1;
        d.p1.y = k.y1 + f->y1;
        d.p2.x = k.x1 + f->x2;
        d.p2.y = k.y1 + f->y2;
        lv_draw_line(layer, &d);
    }
}

/* laufende Punkte (ueber allem) */
static void energie_zeichnen_post(lv_event_t *ev)
{
    energie_t *e = lv_event_get_user_data(ev);
    if (!e->wurzel || e->tag || e->punkt_abstand <= 0) {
        return;
    }
    lv_layer_t *layer = lv_event_get_layer(ev);
    lv_area_t k;
    lv_obj_get_coords(e->wurzel, &k);
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.radius = LV_RADIUS_CIRCLE;
    r.bg_opa = LV_OPA_COVER;
    for (int i = 0; i < K_ANZ; i++) {
        const fluss_t *f = &e->fl[i];
        if (!f->aktiv || f->p == 0) {
            continue;
        }
        float dx = (float)(f->x2 - f->x1), dy = (float)(f->y2 - f->y1);
        float l = sqrtf(dx * dx + dy * dy);
        if (l < 1.0f) {
            continue;
        }
        r.bg_color = sichtbare_farbe(f->farbe);
        for (float s = f->ph; s <= l; s += (float)e->punkt_abstand) {
            /* > 0: von der Quelle zum Haus, < 0: vom Haus zur Quelle */
            float t = (f->p > 0 ? s : l - s) / l;
            int32_t x = k.x1 + f->x1 + (int32_t)lroundf(dx * t);
            int32_t y = k.y1 + f->y1 + (int32_t)lroundf(dy * t);
            lv_area_t a = {x - e->punkt_r, y - e->punkt_r, x + e->punkt_r, y + e->punkt_r};
            lv_draw_rect(layer, &r, &a);
        }
    }
}

static lv_obj_t *ring_neu(lv_obj_t *eltern, uint32_t farbe, bool grund)
{
    lv_obj_t *a = lv_arc_create(eltern);
    lv_obj_remove_style_all(a);
    lv_obj_add_flag(a, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_SCROLLABLE);
    lv_arc_set_rotation(a, 270);   /* 0 Grad = oben */
    lv_arc_set_bg_angles(a, 0, 360);
    lv_obj_set_style_arc_rounded(a, false, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(a, false, LV_PART_INDICATOR);
    if (grund) {
        lv_obj_set_style_arc_color(a, lv_color_hex(farbe), LV_PART_MAIN);
        lv_obj_set_style_arc_opa(a, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_arc_opa(a, LV_OPA_TRANSP, LV_PART_INDICATOR);
    } else {
        lv_obj_set_style_arc_opa(a, LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_arc_color(a, lv_color_hex(farbe), LV_PART_INDICATOR);
        lv_obj_set_style_arc_opa(a, LV_OPA_COVER, LV_PART_INDICATOR);
        lv_arc_set_angles(a, 0, 0);
        lv_obj_add_flag(a, LV_OBJ_FLAG_HIDDEN);
    }
    return a;
}

static void energie_aufbauen(energie_t *e, const cJSON *cfg)
{
    const cJSON *ej = cJSON_GetObjectItem(cfg, "energie");
    e->tag = strcmp(text_aus(ej, "modus"), "tag") == 0;
    e->farbe_einsp = FARBE_EINSP;
    e->farbe_laden = FARBE_LADEN;
    for (int i = 0; i < K_ANZ; i++) {
        e->k[i].farbe = KREIS_FARBE[i];
    }
    e->k[K_HAUS].konfiguriert = true;

    /* Rollen: Farbe je Kreis. Vorrang: genaue Rolle (z. B. "netz") vor Bezugsrolle
       ("netz_bezug", "akku_entladen"); Einspeisung/Laden/SoC faerben den Kreis nicht. */
    const cJSON *ro;
    int vorrang[K_ANZ] = {0};
    cJSON_ArrayForEach(ro, cJSON_GetObjectItem(ej, "rollen")) {
        const char *r = text_aus(ro, "r");
        if (!strcmp(r, "netz_einsp")) {
            e->farbe_einsp = farbe_aus(ro, "f", FARBE_EINSP);
        } else if (!strcmp(r, "akku_laden")) {
            e->farbe_laden = farbe_aus(ro, "f", FARBE_LADEN);
        }
        int ki = kreis_fuer_rolle(r);
        if (ki < 0) {
            continue;
        }
        e->k[ki].konfiguriert = true;
        int v = !strchr(r, '_') ? 2 : (!strcmp(r, "netz_bezug") || !strcmp(r, "akku_entladen")) ? 1 : 0;
        if (v > vorrang[ki]) {
            vorrang[ki] = v;
            e->k[ki].farbe = farbe_aus(ro, "f", KREIS_FARBE[ki]);
        }
    }

    /* Ring zuerst (liegt unter den Kreisen) */
    e->ring_grund = ring_neu(e->wurzel, FARBE_RING_GRUND, true);
    e->ring[0] = ring_neu(e->wurzel, e->k[K_NETZ].farbe, false);
    e->ring[1] = ring_neu(e->wurzel, e->k[K_PV].farbe, false);
    e->ring[2] = ring_neu(e->wurzel, e->k[K_AKKU].farbe, false);

    for (int i = 0; i < K_ANZ; i++) {
        kreis_t *k = &e->k[i];
        lv_obj_t *o = lv_obj_create(e->wurzel);
        lv_obj_remove_style_all(o);
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_color(o, sichtbare_farbe(k->farbe), 0);
        lv_obj_set_style_border_opa(o, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(o, lv_color_hex(k->farbe), 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_20, 0);
        lv_obj_set_flex_flow(o, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(o, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        k->kreis = o;
        k->sym = label_neu(o);
        lv_obj_set_style_text_color(k->sym, sichtbare_farbe(k->farbe), 0);
        char sym[5];
        if (schrift_symbol_utf8(KREIS_SYMBOL[i], sym)) {
            lv_label_set_text(k->sym, sym);
        }
        k->wert = label_neu(o);
        k->wert2 = label_neu(o);
        lv_obj_add_flag(k->wert2, LV_OBJ_FLAG_HIDDEN);
    }

    e->modus_lbl = label_neu(e->wurzel);
    lv_obj_set_style_text_opa(e->modus_lbl, LV_OPA_60, 0);

    /* Antippen: die Wurzel bleibt nicht anklickbar, der Klick geht an die Kachel
       (ui.c sendet aktion/<id>, Symcon wechselt den Modus und schickt neue Pakete) */
    lv_obj_add_event_cb(e->wurzel, energie_zeichnen_main, LV_EVENT_DRAW_MAIN, e);
    lv_obj_add_event_cb(e->wurzel, energie_zeichnen_post, LV_EVENT_DRAW_POST, e);
}

static void energie_paket(energie_t *e, const cJSON *p)
{
    /* Modus des Pakets: Feld "modus", sonst an den Feldern erkennen */
    bool tag;
    const char *m = text_aus(p, "modus");
    if (m[0]) {
        tag = strcmp(m, "tag") == 0;
    } else if (cJSON_GetObjectItem(p, "bezug") || cJSON_GetObjectItem(p, "einsp")
               || cJSON_GetObjectItem(p, "laden") || cJSON_GetObjectItem(p, "entl")) {
        tag = true;
    } else if (cJSON_GetObjectItem(p, "netz") || cJSON_GetObjectItem(p, "akku") || cJSON_GetObjectItem(p, "soc")) {
        tag = false;
    } else {
        tag = e->tag;   /* nicht unterscheidbar (z. B. nur PV/Haus): gilt fuer den angezeigten Modus */
    }

    werte_t *w = tag ? &e->w_tag : &e->w_leistung;
    memset(w, 0, sizeof(*w));
    w->gueltig = true;
    for (int f = 0; f < F_ANZ; f++) {
        if (ganzzahl(cJSON_GetObjectItem(p, FELD_NAME[f]), &w->v[f])) {
            w->da |= 1u << f;
        }
    }
    const cJSON *r = cJSON_GetObjectItem(p, "r");
    if (cJSON_IsArray(r) && cJSON_GetArraySize(r) >= 3) {
        w->r_da = true;
        for (int i = 0; i < 3; i++) {
            if (!ganzzahl(cJSON_GetArrayItem(r, i), &w->r[i])) {
                w->r[i] = 0;
            }
        }
    }
    /* die Anzeige folgt immer dem Modus des Pakets (Symcon entscheidet) */
    e->tag = tag;
    energie_darstellen(e);
}

/* ------------------------------------------------------------------ Balken */

static void balken_plakette(energie_t *e)
{
    if (!e->plakette_lbl) {
        return;
    }
    char t[32];
    if (!e->b_gueltig) {
        strcpy(t, "--");
    } else {
        int64_t s = 0;
        if (e->b_sum_da) {
            s = e->b_sum;
        } else if (e->b_einfach) {
            for (int i = 0; i < e->b_n; i++) s += e->b_w[i];
        } else {
            /* "sum" (Hausverbrauch) fehlt: Naeherung aus Bezug, PV und Entladung */
            for (int i = 0; i < e->b_n; i++) s += e->b_reihe[B_BEZUG][i] + e->b_reihe[B_PV][i] + e->b_reihe[B_ENTL][i];
        }
        int32_t s32 = (int32_t)LV_CLAMP(-2000000000LL, s, 2000000000LL);
        if (e->b_einfach && e->b_m3) {
            fmt_m3(t, sizeof(t), s32);
        } else {
            fmt_wh(t, sizeof(t), s32);
        }
    }
    uint32_t bg = e->b_einfach ? e->b_farbe_einfach : FARBE_PLAKETTE;
    lv_obj_set_style_bg_color(e->plakette, lv_color_hex(bg), 0);
    lv_obj_set_style_text_color(e->plakette_lbl, text_farbe_fuer(bg), 0);
    if (strcmp(lv_label_get_text(e->plakette_lbl), t) != 0) {
        lv_label_set_text(e->plakette_lbl, t);
    }
}

static void balken_layout(energie_t *e)
{
    int32_t W = lv_obj_get_width(e->wurzel);
    int32_t H = lv_obj_get_height(e->wurzel);
    if (W <= 0 || H <= 0) {
        return;
    }
    int klein_px = stufe(TEXT_STUFEN, ANZ(TEXT_STUFEN), LV_CLAMP(14, LV_MIN(W / 16, H / 9), 24));
    e->klein = schrift_text(klein_px);
    int32_t zeile = lv_font_get_line_height(e->klein);

    lv_obj_set_style_text_font(e->plakette_lbl, e->klein, 0);
    lv_obj_set_style_pad_hor(e->plakette, zeile / 2, 0);
    lv_obj_set_style_pad_ver(e->plakette, 2, 0);
    lv_obj_set_style_radius(e->plakette, (zeile + 4) / 2, 0);
    lv_obj_align(e->plakette, LV_ALIGN_TOP_RIGHT, 0, 0);
    if (e->titel) {
        lv_obj_set_style_text_font(e->titel, e->klein, 0);
        lv_obj_set_width(e->titel, W * 55 / 100);
        lv_obj_align(e->titel, LV_ALIGN_TOP_LEFT, 0, 2);
    }

    int32_t kopf = zeile + 4 + 6;
    e->px = 0;
    e->pb = W;
    e->py = kopf;
    e->ph = H - kopf - zeile - 2;
    if (e->ph < 10) {
        e->ph = 10;
    }

    static const int STUNDE[4] = {0, 6, 12, 18};
    static const char *const TXT[4] = {"0", "6", "12", "18"};
    for (int i = 0; i < 4; i++) {
        if (!e->achse[i]) {
            continue;
        }
        lv_obj_set_style_text_font(e->achse[i], e->klein, 0);
        lv_label_set_text(e->achse[i], TXT[i]);
        lv_point_t g;
        lv_text_get_size(&g, TXT[i], e->klein, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        /* mittig unter dem Balken der Stunde */
        int32_t x = e->px + STUNDE[i] * e->pb / STUNDEN + e->pb / (2 * STUNDEN) - g.x / 2;
        lv_obj_set_pos(e->achse[i], LV_MAX(0, x), H - zeile);
    }
    balken_plakette(e);
    lv_obj_invalidate(e->wurzel);
}

static void rechteck(lv_layer_t *layer, lv_draw_rect_dsc_t *d, int32_t x1, int32_t y1, int32_t x2, int32_t y2)
{
    if (x2 < x1 || y2 < y1) {
        return;
    }
    lv_area_t a = {x1, y1, x2, y2};
    lv_draw_rect(layer, d, &a);
}

static void balken_zeichnen(lv_event_t *ev)
{
    energie_t *e = lv_event_get_user_data(ev);
    if (!e->wurzel || e->pb <= 0) {
        return;
    }
    lv_layer_t *layer = lv_event_get_layer(ev);
    lv_area_t k;
    lv_obj_get_coords(e->wurzel, &k);
    int32_t ox = k.x1 + e->px, oy = k.y1 + e->py;

    /* bei schmaler Kachel 12 Balken (je zwei Stunden zusammengefasst) */
    int gruppe = e->pb < 200 ? 2 : 1;
    int anzahl = STUNDEN / gruppe;
    int32_t pos[STUNDEN] = {0}, neg[STUNDEN] = {0};
    int32_t teil[STUNDEN][B_ANZ];
    memset(teil, 0, sizeof(teil));
    int64_t pos_max = 0, neg_max = 0;
    int gefuellt = 0;
    if (e->b_gueltig) {
        for (int h = 0; h < e->b_n && h < STUNDEN; h++) {
            int g = h / gruppe;
            gefuellt = g + 1;
            if (e->b_einfach) {
                teil[g][0] += LV_MAX(0, e->b_w[h]);
            } else {
                for (int r = 0; r < B_ANZ; r++) {
                    teil[g][r] += LV_MAX(0, e->b_reihe[r][h]);
                }
            }
        }
        for (int g = 0; g < gefuellt; g++) {
            if (e->b_einfach) {
                pos[g] = teil[g][0];
            } else {
                pos[g] = teil[g][B_BEZUG] + teil[g][B_PV] + teil[g][B_ENTL];
                neg[g] = teil[g][B_EINSP] + teil[g][B_LADEN];
            }
            pos_max = LV_MAX(pos_max, pos[g]);
            neg_max = LV_MAX(neg_max, neg[g]);
        }
    }
    /* gleicher Massstab oben und unten; Nulllinie anteilig */
    int64_t gesamt = pos_max + neg_max;
    int32_t null_y = gesamt > 0 ? oy + (int32_t)(e->ph * pos_max / gesamt) : oy + e->ph;

    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_opa = LV_OPA_COVER;

    if (gesamt > 0) {
        for (int g = 0; g < gefuellt; g++) {
            int32_t x1 = ox + g * e->pb / anzahl;
            int32_t x2 = ox + (g + 1) * e->pb / anzahl - 1;
            int32_t luecke = (x2 - x1 + 1) >= 6 ? LV_MAX(1, (x2 - x1 + 1) / 5) : 0;
            x2 -= luecke;
            bool laufend = g == gefuellt - 1;
            if (e->b_einfach) {
                lv_color_t c = lv_color_hex(e->b_farbe_einfach);
                d.bg_color = laufend ? lv_color_lighten(c, LV_OPA_30) : c;
                int32_t y = null_y - (int32_t)((int64_t)pos[g] * e->ph / gesamt);
                rechteck(layer, &d, x1, y, x2, null_y - 1);
                continue;
            }
            /* nach oben: Bezug, PV, Entladung */
            int64_t kum = 0;
            static const int OBEN[3] = {B_BEZUG, B_PV, B_ENTL};
            for (int i = 0; i < 3; i++) {
                int32_t v = teil[g][OBEN[i]];
                if (v <= 0) {
                    continue;
                }
                int32_t yu = null_y - (int32_t)(kum * e->ph / gesamt);
                kum += v;
                int32_t yo = null_y - (int32_t)(kum * e->ph / gesamt);
                lv_color_t c = lv_color_hex(e->b_farbe[OBEN[i]]);
                d.bg_color = laufend ? lv_color_lighten(c, LV_OPA_30) : c;
                rechteck(layer, &d, x1, yo, x2, yu - 1);
            }
            /* nach unten: Einspeisung, Laden */
            kum = 0;
            static const int UNTEN[2] = {B_EINSP, B_LADEN};
            for (int i = 0; i < 2; i++) {
                int32_t v = teil[g][UNTEN[i]];
                if (v <= 0) {
                    continue;
                }
                int32_t yo = null_y + (int32_t)(kum * e->ph / gesamt);
                kum += v;
                int32_t yu = null_y + (int32_t)(kum * e->ph / gesamt);
                lv_color_t c = lv_color_hex(e->b_farbe[UNTEN[i]]);
                d.bg_color = laufend ? lv_color_lighten(c, LV_OPA_30) : c;
                rechteck(layer, &d, x1, yo + 1, x2, yu);
            }
        }
    }

    /* Nulllinie */
    d.bg_color = lv_obj_get_style_text_color(e->wurzel, 0);
    d.bg_opa = LV_OPA_50;
    rechteck(layer, &d, ox, null_y, ox + e->pb - 1, null_y);
}

static void balken_aufbauen(energie_t *e, const cJSON *cfg)
{
    const cJSON *bj = cJSON_GetObjectItem(cfg, "balken");
    e->b_einfach = strcmp(text_aus(bj, "ansicht"), "einfach") == 0;
    for (int i = 0; i < B_ANZ; i++) {
        e->b_farbe[i] = BALKEN_STANDARD[i];
    }
    e->b_farbe_einfach = FARBE_NETZ;
    e->b_m3 = false;

    const cJSON *ro;
    bool erste = true;
    cJSON_ArrayForEach(ro, cJSON_GetObjectItem(bj, "rollen")) {
        const char *r = text_aus(ro, "r");
        for (int i = 0; i < B_ANZ; i++) {
            if (!strcmp(r, BALKEN_ROLLE[i]) || (i == B_BEZUG && !strcmp(r, "netz"))
                || (i == B_ENTL && !strcmp(r, "akku"))) {
                e->b_farbe[i] = farbe_aus(ro, "f", BALKEN_STANDARD[i]);
            }
        }
        if (erste) {
            /* einfache Ansicht: erste Rolle bestimmt Farbe und Einheit */
            erste = false;
            bool gas = !strcmp(r, "gas"), wasser = !strcmp(r, "wasser");
            e->b_m3 = gas || wasser;
            int ki = kreis_fuer_rolle(r);
            uint32_t standard = gas ? FARBE_GAS : wasser ? FARBE_WASSER : ki >= 0 ? KREIS_FARBE[ki] : FARBE_NETZ;
            e->b_farbe_einfach = farbe_aus(ro, "f", standard);
        }
    }

    e->plakette = lv_obj_create(e->wurzel);
    lv_obj_remove_style_all(e->plakette);
    lv_obj_remove_flag(e->plakette, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(e->plakette, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(e->plakette, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(e->plakette, LV_OPA_COVER, 0);
    e->plakette_lbl = label_neu(e->plakette);

    for (int i = 0; i < 4; i++) {
        e->achse[i] = label_neu(e->wurzel);
        lv_obj_set_style_text_opa(e->achse[i], LV_OPA_60, 0);
    }
    lv_obj_add_event_cb(e->wurzel, balken_zeichnen, LV_EVENT_DRAW_MAIN, e);
}

/* Zahlenreihe mit hoechstens 24 Werten; fehlende Werte = 0. Liefert die Laenge. */
static int reihe_lesen(const cJSON *a, int32_t *ziel)
{
    memset(ziel, 0, STUNDEN * sizeof(int32_t));
    if (!cJSON_IsArray(a)) {
        return 0;
    }
    int n = 0;
    const cJSON *z;
    cJSON_ArrayForEach(z, a) {
        if (n >= STUNDEN) {
            break;
        }
        if (!ganzzahl(z, &ziel[n])) {
            ziel[n] = 0;
        }
        n++;
    }
    return n;
}

static void balken_paket(energie_t *e, const cJSON *p)
{
    int laenge = 0;
    const cJSON *w = cJSON_GetObjectItem(p, "w");
    if (cJSON_IsArray(w)) {
        e->b_einfach = true;
        laenge = reihe_lesen(w, e->b_w);
    } else {
        e->b_einfach = false;
        for (int i = 0; i < B_ANZ; i++) {
            int l = reihe_lesen(cJSON_GetObjectItem(p, BALKEN_FELD[i]), e->b_reihe[i]);
            if (l > laenge) {
                laenge = l;
            }
        }
    }
    int32_t n;
    e->b_n = ganzzahl(cJSON_GetObjectItem(p, "n"), &n) ? LV_CLAMP(0, n, STUNDEN) : laenge;
    e->b_sum_da = ganzzahl(cJSON_GetObjectItem(p, "sum"), &e->b_sum);
    e->b_gueltig = true;
    if (e->wurzel) {
        balken_plakette(e);
        lv_obj_invalidate(e->wurzel);
    }
}

/* ------------------------------------------------------------------ Gemeinsam */

static void wurzel_groesse(lv_event_t *ev)
{
    energie_t *e = lv_event_get_user_data(ev);
    if (!e->wurzel) {
        return;
    }
    if (e->art == ART_ENERGIE) {
        energie_layout(e);
    } else {
        balken_layout(e);
    }
}

/* LVGL loescht die Wurzel (z. B. mit der Seite): Zeiger ungueltig machen */
static void wurzel_geloescht(lv_event_t *ev)
{
    energie_t *e = lv_event_get_user_data(ev);
    e->wurzel = NULL;
    e->titel = e->modus_lbl = NULL;
    e->ring_grund = NULL;
    memset(e->ring, 0, sizeof(e->ring));
    for (int i = 0; i < K_ANZ; i++) {
        e->k[i].kreis = e->k[i].sym = e->k[i].wert = e->k[i].wert2 = NULL;
        e->fl[i].aktiv = false;
    }
    e->plakette = e->plakette_lbl = NULL;
    memset(e->achse, 0, sizeof(e->achse));
    liste_entfernen(e);
}

void *ui_energie_erzeugen(lv_obj_t *kachel, const char *typ, const cJSON *cfg)
{
    if (!kachel || !typ) {
        return NULL;
    }
    art_t art;
    if (!strcmp(typ, "energie")) {
        art = ART_ENERGIE;
    } else if (!strcmp(typ, "balken")) {
        art = ART_BALKEN;
    } else {
        ESP_LOGW(TAG, "unbekannter Typ \"%s\"", typ);
        return NULL;
    }
    energie_t *e = heap_caps_calloc(1, sizeof(energie_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!e) {
        e = calloc(1, sizeof(energie_t));
    }
    if (!e) {
        ESP_LOGE(TAG, "kein Speicher");
        return NULL;
    }
    e->art = art;

    /* Wurzel: fuellt die Innenflaeche der Kachel, ausserhalb des Kachel-Layouts */
    lv_obj_t *w = lv_obj_create(kachel);
    lv_obj_remove_style_all(w);
    lv_obj_add_flag(w, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_remove_flag(w, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(w, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(w, 0, 0);
    lv_obj_set_size(w, lv_pct(100), lv_pct(100));
    e->wurzel = w;

    const char *titel = text_aus(cfg, "text");
    if (titel[0]) {
        e->titel = label_neu(w);
        lv_label_set_text(e->titel, titel);
        lv_label_set_long_mode(e->titel, LV_LABEL_LONG_DOT);
    }

    if (art == ART_ENERGIE) {
        energie_aufbauen(e, cfg);
    } else {
        balken_aufbauen(e, cfg);
    }
    lv_obj_add_event_cb(w, wurzel_groesse, LV_EVENT_SIZE_CHANGED, e);
    lv_obj_add_event_cb(w, wurzel_geloescht, LV_EVENT_DELETE, e);
    liste_eintragen(e);

    /* Groesse evtl. schon bekannt, sonst folgt LV_EVENT_SIZE_CHANGED */
    lv_obj_update_layout(w);
    if (art == ART_ENERGIE) {
        energie_layout(e);
        energie_darstellen(e);
    } else {
        balken_layout(e);
    }
    return e;
}

void ui_energie_paket(void *h, const cJSON *paket)
{
    energie_t *e = h;
    if (!e || !cJSON_IsObject(paket)) {
        return;
    }
    if (e->art == ART_ENERGIE) {
        energie_paket(e, paket);
    } else {
        balken_paket(e, paket);
    }
}

void ui_energie_freigeben(void *h)
{
    energie_t *e = h;
    if (!e) {
        return;
    }
    if (e->wurzel) {
        lv_obj_delete(e->wurzel);   /* loest wurzel_geloescht aus */
    }
    liste_entfernen(e);             /* falls schon geloescht: harmlos */
    heap_caps_free(e);
}
