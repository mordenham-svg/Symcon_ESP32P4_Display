/*
 * ui_diagramm.c – Diagramm-Kacheln
 *
 *  - Typ "balken": Balkendiagramm mit bis zu 4 Reihen, nebeneinander oder gestapelt;
 *    negative Werte zeigen von der Nulllinie nach unten. Laufendes Intervall heller.
 *  - Typ "linie": Liniendiagramm mit bis zu 4 Linien; null-Werte = Luecke,
 *    laufendes Intervall als heller Streifen mit Punkt markiert.
 *
 * Alles wird einmal je Paket/Groessenaenderung in ein Bild (lv_canvas, RGB565) gezeichnet:
 * Titel (Kachel-Text) und Legende oben, y-Achse links (Texte aus y.txt), Zeitachse unten
 * (4-6 Marken aus t0/dt, "HH" bzw. "TT." bei Tagesraster). Die Aufteilung richtet sich
 * nach der Kachelgroesse (LV_EVENT_SIZE_CHANGED); flache Kacheln (2 x 1) bekommen
 * weniger Achsenbeschriftung und eine einzeilige, gekuerzte Legende.
 *
 * Formate: docs/schnittstelle-kacheln-3.md 3.3 (Paket) und 3.4 (config).
 * Alle Funktionen laufen im LVGL-Kontext (Display-Lock gehalten).
 *
 * Lebensdauer wie ui_energie.c: Loescht LVGL die Wurzel (z. B. mit der Seite), setzt
 * LV_EVENT_DELETE den Zeiger auf NULL; ui_diagramm_freigeben() loescht die Wurzel,
 * falls sie noch lebt, und gibt danach den Speicher frei.
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include "ui_diagramm.h"
#include "schrift.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "ui_diagramm";

#define REIHEN_MAX   4
#define WERTE_MAX    400     /* Obergrenze je Reihe (Raster laut 3.2 hoechstens 96) */
#define YTXT_MAX     6
#define MARKEN_MAX   8
#define KANDIDATEN   64
#define LG_LAENGE    64

/* Standardfarben Nr. i (3.1) */
static const uint32_t STANDARD_FARBE[REIHEN_MAX] = {0xf2b33d, 0x3b82f6, 0x2dd4bf, 0xa855f7};

/* Schriftstufen wie ui.c / ui_energie.c */
static const int TEXT_STUFEN[] = {44, 40, 36, 32, 28, 24, 22, 20, 18, 16, 14};
#define ANZ(a) ((int)(sizeof(a) / sizeof((a)[0])))

typedef struct {
    int32_t x;               /* relativ zur Wurzel (Mitte des Textes) */
    char    t[8];
} marke_t;

typedef struct diagramm_s {
    lv_obj_t *wurzel;        /* NULL, sobald LVGL die Objekte geloescht hat */
    bool      linie;         /* false = balken */
    bool      gestapelt;
    bool      legende;
    char      titel[64];

    /* config */
    int       cfg_n;
    uint32_t  farbe[REIHEN_MAX];
    char      name[REIHEN_MAX][32];

    /* Paket */
    bool      gueltig;
    int64_t   t0;
    int32_t   dt;
    int       n;
    int       jetzt;         /* -1 = keins */
    int       nr;            /* Reihen im Paket */
    float    *w;             /* nr * n Werte, NAN = keine Daten */
    int       w_platz;       /* Anzahl reservierter Werte */
    char      lg[REIHEN_MAX][LG_LAENGE];
    bool      y_da;
    float     y_min, y_max;
    int       ytxt_n;
    char      ytxt[YTXT_MAX][24];

    /* Aufteilung (relativ zur Wurzel) */
    const lv_font_t *font;
    int32_t   zeile;         /* Zeilenhoehe */
    char      titel_kurz[64];
    int32_t   titel_b;
    int       lg_anz;        /* gezeigte Legendeneintraege */
    int32_t   lg_x[REIHEN_MAX], lg_y[REIHEN_MAX];
    char      lg_kurz[REIHEN_MAX][LG_LAENGE];
    int32_t   px, py, pb, ph; /* Zeichenflaeche */
    int32_t   y_b;           /* Breite der y-Beschriftung (0 = keine) */
    bool      y_nur_ende;    /* nur unterste und oberste Beschriftung */
    bool      zeitachse;
    int       marken_n;
    marke_t   marke[MARKEN_MAX];
    int32_t   linie_b;

    /* fertig gezeichnetes Bild (RGB565): beim Wischen wird nur noch das Bild
       verschoben, statt alles in jedem 50-Zeilen-Streifen neu zu zeichnen */
    lv_draw_buf_t *bild;
} diagramm_t;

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

static const char *text_aus(const cJSON *o, const char *name)
{
    const cJSON *t = cJSON_GetObjectItem(o, name);
    return cJSON_IsString(t) ? t->valuestring : "";
}

static bool wahr_aus(const cJSON *o, const char *name, bool standard)
{
    const cJSON *b = cJSON_GetObjectItem(o, name);
    if (cJSON_IsBool(b)) {
        return cJSON_IsTrue(b);
    }
    if (cJSON_IsNumber(b)) {
        return b->valuedouble != 0;
    }
    return standard;
}

static void kopieren(char *ziel, size_t groesse, const char *quelle)
{
    snprintf(ziel, groesse, "%s", quelle ? quelle : "");
}

static int32_t text_breite(const lv_font_t *f, const char *t)
{
    lv_point_t g;
    lv_text_get_size(&g, t, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return g.x;
}

/* Text auf hoechstens max_b Pixel kuerzen (UTF-8-sicher, ".." am Ende) */
static void kuerzen(char *ziel, size_t groesse, const char *quelle, const lv_font_t *f, int32_t max_b)
{
    kopieren(ziel, groesse, quelle);
    if (max_b <= 0) {
        ziel[0] = 0;
        return;
    }
    if (text_breite(f, ziel) <= max_b) {
        return;
    }
    size_t l = strlen(ziel);
    while (l > 0) {
        do {
            l--;
        } while (l > 0 && ((unsigned char)ziel[l] & 0xc0) == 0x80);
        if (l + 3 > groesse) {
            continue;
        }
        memcpy(ziel + l, "..", 3);
        if (text_breite(f, ziel) <= max_b) {
            return;
        }
    }
    ziel[0] = 0;
}

/* ------------------------------------------------------------------ Aufteilung */

/* Wert -> y (absolut-unabhaengig: relativ zur Wurzel) */
static int32_t y_von(const diagramm_t *d, float v)
{
    float span = d->y_max - d->y_min;
    if (span <= 0) {
        span = 1;
    }
    float t = (v - d->y_min) / span;
    if (t < -0.02f) {
        t = -0.02f;
    } else if (t > 1.02f) {
        t = 1.02f;
    }
    return d->py + d->ph - (int32_t)lroundf(t * (float)d->ph);
}

/* Zeit -> x relativ zur Wurzel */
static int32_t x_von(const diagramm_t *d, double t)
{
    double span = (double)d->n * d->dt;
    if (span <= 0) {
        return d->px;
    }
    return d->px + (int32_t)lround((t - (double)d->t0) / span * d->pb);
}

static void marken_berechnen(diagramm_t *d)
{
    d->marken_n = 0;
    if (!d->gueltig || !d->zeitachse || d->n <= 0 || d->dt <= 0 || d->pb <= 0) {
        return;
    }
    int64_t span = (int64_t)d->n * d->dt;
    bool tage = d->dt >= 86400 || span > 2 * 86400;

    /* Platz: Marken duerfen sich nicht beruehren */
    int32_t tb = text_breite(d->font, tage ? "00." : "00") + d->zeile;
    int max_marken = LV_CLAMP(2, (int)(d->pb / LV_MAX(1, tb)), 6);

    /* Kandidaten: volle Stunden (Stundenformat) bzw. Mitternacht (Tagesformat) */
    int64_t kt[KANDIDATEN];
    int     kw[KANDIDATEN];   /* Stunde bzw. Tag im Monat */
    int     kn = 0;
    int64_t t = ((d->t0 + 3599) / 3600) * 3600;
    int64_t ende = d->t0 + span;
    for (; t <= ende && kn < KANDIDATEN; t += 3600) {
        if (!d->linie && t >= ende) {
            break;   /* Balken: Marke nur fuer vorhandene Intervalle */
        }
        time_t tt = (time_t)t;
        struct tm tm;
        localtime_r(&tt, &tm);
        if (tm.tm_min != 0) {
            continue;   /* Zeitzone mit halben Stunden: nur volle Stunden */
        }
        if (tage) {
            if (tm.tm_hour == 0) {
                kt[kn] = t;
                kw[kn++] = tm.tm_mday;
            }
        } else {
            kt[kn] = t;
            kw[kn++] = tm.tm_hour;
        }
    }
    if (kn == 0) {
        return;
    }

    static const int STD_SCHRITT[] = {1, 2, 3, 4, 6, 12, 24};
    static const int TAG_SCHRITT[] = {1, 2, 5, 10, 15};
    const int *schritte = tage ? TAG_SCHRITT : STD_SCHRITT;
    int s_anz = tage ? ANZ(TAG_SCHRITT) : ANZ(STD_SCHRITT);
    for (int s = 0; s < s_anz; s++) {
        int schritt = schritte[s];
        int anz = 0;
        for (int i = 0; i < kn; i++) {
            int wert = tage ? kw[i] - 1 : kw[i];
            if (wert % schritt == 0) {
                anz++;
            }
        }
        if (anz > max_marken && s < s_anz - 1) {
            continue;
        }
        for (int i = 0; i < kn && d->marken_n < MARKEN_MAX; i++) {
            int wert = tage ? kw[i] - 1 : kw[i];
            if (wert % schritt != 0) {
                continue;
            }
            marke_t *m = &d->marke[d->marken_n++];
            /* Balken: Marke mittig unter dem Balken, der zu dieser Zeit beginnt */
            double tmitte = (double)kt[i] + (d->linie ? 0.0 : d->dt / 2.0);
            m->x = x_von(d, tmitte);
            if (tage) {
                snprintf(m->t, sizeof(m->t), "%d.", kw[i] % 100);
            } else {
                snprintf(m->t, sizeof(m->t), "%d", kw[i] % 100);
            }
        }
        break;
    }
}

static void rendern(diagramm_t *d);

static void aufteilen(diagramm_t *d)
{
    if (!d->wurzel) {
        return;
    }
    int32_t W = lv_obj_get_width(d->wurzel);
    int32_t H = lv_obj_get_height(d->wurzel);
    if (W <= 0 || H <= 0) {
        return;
    }
    d->font = schrift_text(stufe(LV_CLAMP(14, LV_MIN(W / 18, H / 7), 22)));
    d->zeile = lv_font_get_line_height(d->font);
    int32_t z = d->zeile;
    int32_t luecke = LV_MAX(4, z / 2);
    bool flach = H < 9 * z;   /* z. B. 2 x 1: alles knapper */
    d->linie_b = LV_CLAMP(2, LV_MIN(W, H) / 90, 4);

    /* ---- Kopf: Titel und Legende ---- */
    int nr = d->gueltig ? d->nr : d->cfg_n;
    nr = LV_MIN(nr, REIHEN_MAX);
    const char *lg_text[REIHEN_MAX];
    for (int i = 0; i < nr; i++) {
        lg_text[i] = (d->gueltig && d->lg[i][0]) ? d->lg[i] : (i < d->cfg_n ? d->name[i] : "");
    }
    int32_t punkt = LV_MAX(6, z / 2);           /* Farbpunkt */
    int32_t eintrag_vor = punkt + LV_MAX(3, z / 4);   /* Punkt + Abstand vor dem Text */

    d->lg_anz = d->legende ? nr : 0;
    int32_t lg_b[REIHEN_MAX];
    int32_t lg_summe = 0;
    for (int i = 0; i < d->lg_anz; i++) {
        lg_b[i] = eintrag_vor + text_breite(d->font, lg_text[i]);
        lg_summe += lg_b[i] + (i ? luecke : 0);
    }

    int32_t titel_voll = d->titel[0] ? text_breite(d->font, d->titel) : 0;
    int32_t kopf = 0;
    if (d->lg_anz == 0) {
        kuerzen(d->titel_kurz, sizeof(d->titel_kurz), d->titel, d->font, W);
        kopf = d->titel[0] ? z : 0;
    } else if (titel_voll + (titel_voll ? luecke * 2 : 0) + lg_summe <= W) {
        /* alles in einer Zeile: Legende rechtsbuendig */
        kopieren(d->titel_kurz, sizeof(d->titel_kurz), d->titel);
        int32_t x = W - lg_summe;
        for (int i = 0; i < d->lg_anz; i++) {
            kopieren(d->lg_kurz[i], LG_LAENGE, lg_text[i]);
            d->lg_x[i] = x;
            d->lg_y[i] = 0;
            x += lg_b[i] + luecke;
        }
        kopf = z;
    } else if (!flach) {
        /* Titel oben, Legende darunter (umbrechen, hoechstens 2 Zeilen) */
        kuerzen(d->titel_kurz, sizeof(d->titel_kurz), d->titel, d->font, W);
        int32_t y = d->titel[0] ? z : 0, x = 0;
        int zeilen = 1;
        for (int i = 0; i < d->lg_anz; i++) {
            if (x > 0 && x + lg_b[i] > W && zeilen < 2) {
                x = 0;
                y += z;
                zeilen++;
            }
            int32_t rest = W - x;
            if (zeilen == 2) {
                /* letzte Zeile: Platz auf die verbleibenden Eintraege aufteilen */
                rest = (W - x - luecke * (d->lg_anz - 1 - i)) / (d->lg_anz - i);
            }
            kuerzen(d->lg_kurz[i], LG_LAENGE, lg_text[i], d->font, LV_MIN(rest, lg_b[i]) - eintrag_vor);
            d->lg_x[i] = x;
            d->lg_y[i] = y;
            x += eintrag_vor + text_breite(d->font, d->lg_kurz[i]) + luecke;
        }
        kopf = y + z;
    } else {
        /* flach: eine Zeile, Titel hoechstens 40 %, Legende gekuerzt */
        kuerzen(d->titel_kurz, sizeof(d->titel_kurz), d->titel, d->font, W * 4 / 10);
        int32_t tb = d->titel_kurz[0] ? text_breite(d->font, d->titel_kurz) + luecke * 2 : 0;
        int32_t frei = W - tb - luecke * (d->lg_anz - 1);
        int32_t je = frei / d->lg_anz;
        /* kurze Eintraege geben Platz an lange ab */
        int lang = 0;
        int32_t ueber = 0;
        for (int i = 0; i < d->lg_anz; i++) {
            if (lg_b[i] <= je) {
                ueber += je - lg_b[i];
            } else {
                lang++;
            }
        }
        int32_t je_lang = lang ? je + ueber / lang : je;
        int32_t breite[REIHEN_MAX], summe = 0;
        for (int i = 0; i < d->lg_anz; i++) {
            int32_t max_b = LV_MIN(lg_b[i], je_lang);
            kuerzen(d->lg_kurz[i], LG_LAENGE, lg_text[i], d->font, max_b - eintrag_vor);
            breite[i] = eintrag_vor + (d->lg_kurz[i][0] ? text_breite(d->font, d->lg_kurz[i]) : 0);
            summe += breite[i] + (i ? luecke : 0);
        }
        int32_t x = W - summe;
        for (int i = 0; i < d->lg_anz; i++) {
            d->lg_x[i] = x;
            d->lg_y[i] = 0;
            x += breite[i] + luecke;
        }
        kopf = z;
    }
    d->titel_b = d->titel_kurz[0] ? text_breite(d->font, d->titel_kurz) : 0;

    /* ---- Zeichenflaeche ---- */
    int32_t oben = kopf ? kopf + LV_MAX(4, z / 3) : z / 2;   /* halbe Zeile fuer die oberste y-Beschriftung */
    int32_t unten = z + 2;
    d->zeitachse = H - oben - unten >= 2 * z;
    if (!d->zeitachse) {
        unten = 2;
    }
    d->py = oben;
    d->ph = LV_MAX(8, H - oben - unten);

    /* y-Beschriftung: alle Texte, wenn genug Hoehe, sonst nur unten/oben */
    d->y_nur_ende = d->ytxt_n > 2 && d->ph < (int32_t)(d->ytxt_n - 1) * z * 5 / 4;
    d->y_b = 0;
    for (int i = 0; i < d->ytxt_n; i++) {
        if (d->y_nur_ende && i != 0 && i != d->ytxt_n - 1) {
            continue;
        }
        d->y_b = LV_MAX(d->y_b, text_breite(d->font, d->ytxt[i]));
    }
    if (d->y_b > W / 3) {
        d->y_b = 0;   /* zu schmal fuer eine Achse */
    }
    d->px = d->y_b ? d->y_b + LV_MAX(4, z / 3) : 0;
    d->pb = LV_MAX(8, W - d->px - (d->linie ? LV_MAX(4, z / 3) : 0));

    marken_berechnen(d);
    rendern(d);
}

/* ------------------------------------------------------------------ Zeichnen */

static void text_zeichnen(lv_layer_t *layer, const diagramm_t *d, const char *t, int32_t x, int32_t y,
                          int32_t breite, lv_text_align_t ausr, lv_opa_t opa)
{
    if (!t || !t[0]) {
        return;
    }
    lv_draw_label_dsc_t l;
    lv_draw_label_dsc_init(&l);
    l.font = d->font;
    l.color = lv_obj_get_style_text_color(d->wurzel, 0);
    l.opa = opa;
    l.align = ausr;
    l.text = t;
    l.text_local = 1;   /* Text kopieren: Zeichnen kann spaeter erfolgen */
    lv_area_t a = {x, y, x + breite - 1, y + d->zeile - 1};
    lv_draw_label(layer, &l, &a);
}

static void rechteck(lv_layer_t *layer, lv_draw_rect_dsc_t *r, int32_t x1, int32_t y1, int32_t x2, int32_t y2)
{
    if (x2 < x1 || y2 < y1) {
        return;
    }
    lv_area_t a = {x1, y1, x2, y2};
    lv_draw_rect(layer, r, &a);
}

static float wert(const diagramm_t *d, int r, int i)
{
    return d->w[r * d->n + i];
}

static uint32_t reihen_farbe(const diagramm_t *d, int r)
{
    return r < d->cfg_n ? d->farbe[r] : STANDARD_FARBE[r % REIHEN_MAX];
}

static void balken_zeichnen(lv_layer_t *layer, const diagramm_t *d, int32_t ox, int32_t oy)
{
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.bg_opa = LV_OPA_COVER;
    int32_t null_y = oy + y_von(d, 0.0f);
    int nr = d->nr;

    for (int i = 0; i < d->n; i++) {
        if (d->jetzt >= 0 && i > d->jetzt) {
            break;
        }
        int32_t x1 = ox + d->px + (int32_t)((int64_t)i * d->pb / d->n);
        int32_t x2 = ox + d->px + (int32_t)((int64_t)(i + 1) * d->pb / d->n) - 1;
        int32_t sb = x2 - x1 + 1;
        int32_t luecke = sb >= 5 ? LV_MAX(1, sb / 5) : 0;
        x2 -= luecke;
        bool laufend = i == d->jetzt;

        if (d->gestapelt) {
            float pos = 0, neg = 0;
            for (int k = 0; k < nr; k++) {
                float v = wert(d, k, i);
                if (isnan(v) || v == 0) {
                    continue;
                }
                lv_color_t c = lv_color_hex(reihen_farbe(d, k));
                r.bg_color = laufend ? lv_color_lighten(c, LV_OPA_30) : c;
                if (v > 0) {
                    int32_t yu = oy + y_von(d, pos);
                    pos += v;
                    int32_t yo = oy + y_von(d, pos);
                    rechteck(layer, &r, x1, yo, x2, yu - 1);
                } else {
                    int32_t yo = oy + y_von(d, neg);
                    neg += v;
                    int32_t yu = oy + y_von(d, neg);
                    rechteck(layer, &r, x1, yo + 1, x2, yu);
                }
            }
        } else {
            int32_t gb = x2 - x1 + 1;
            for (int k = 0; k < nr; k++) {
                float v = wert(d, k, i);
                if (isnan(v) || v == 0) {
                    continue;
                }
                int32_t bx1 = x1 + gb * k / nr;
                int32_t bx2 = x1 + gb * (k + 1) / nr - 1;
                if (bx2 < bx1) {
                    bx2 = bx1;
                }
                lv_color_t c = lv_color_hex(reihen_farbe(d, k));
                r.bg_color = laufend ? lv_color_lighten(c, LV_OPA_30) : c;
                int32_t y = oy + y_von(d, v);
                if (v > 0) {
                    rechteck(layer, &r, bx1, y, bx2, null_y - 1);
                } else {
                    rechteck(layer, &r, bx1, null_y + 1, bx2, y);
                }
            }
        }
    }

    /* Nulllinie */
    r.bg_color = lv_obj_get_style_text_color(d->wurzel, 0);
    r.bg_opa = LV_OPA_50;
    rechteck(layer, &r, ox + d->px, null_y, ox + d->px + d->pb - 1, null_y);
}

static void linien_zeichnen(lv_layer_t *layer, const diagramm_t *d, int32_t ox, int32_t oy)
{
    /* laufendes Intervall: heller Streifen */
    if (d->jetzt >= 0 && d->jetzt < d->n) {
        lv_draw_rect_dsc_t s;
        lv_draw_rect_dsc_init(&s);
        s.bg_color = lv_obj_get_style_text_color(d->wurzel, 0);
        s.bg_opa = LV_OPA_10;
        int32_t x1 = ox + d->px + (int32_t)((int64_t)d->jetzt * d->pb / d->n);
        int32_t x2 = ox + d->px + (int32_t)((int64_t)(d->jetzt + 1) * d->pb / d->n) - 1;
        rechteck(layer, &s, x1, oy + d->py, LV_MAX(x1, x2), oy + d->py + d->ph - 1);
    }

    lv_draw_line_dsc_t l;
    lv_draw_line_dsc_init(&l);
    l.width = d->linie_b;
    l.round_start = 1;
    l.round_end = 1;
    lv_draw_rect_dsc_t p;
    lv_draw_rect_dsc_init(&p);
    p.radius = LV_RADIUS_CIRCLE;
    p.bg_opa = LV_OPA_COVER;
    int32_t pr = d->linie_b + 1;

    for (int k = 0; k < d->nr; k++) {
        lv_color_t c = lv_color_hex(reihen_farbe(d, k));
        l.color = c;
        p.bg_color = c;
        bool vorher = false;
        int32_t vx = 0, vy = 0;
        for (int i = 0; i < d->n; i++) {
            float v = wert(d, k, i);
            if (isnan(v)) {
                vorher = false;
                continue;
            }
            /* Punkt in der Mitte des Intervalls */
            int32_t x = ox + d->px + (int32_t)(((int64_t)i * 2 + 1) * d->pb / (2 * d->n));
            int32_t y = oy + y_von(d, v);
            bool einzeln = !vorher && (i + 1 >= d->n || isnan(wert(d, k, i + 1)));
            if (vorher) {
                l.p1.x = vx;
                l.p1.y = vy;
                l.p2.x = x;
                l.p2.y = y;
                lv_draw_line(layer, &l);
            }
            if (einzeln || i == d->jetzt) {
                int32_t rr = i == d->jetzt ? pr + 1 : pr - 1;
                lv_area_t a = {x - rr, y - rr, x + rr, y + rr};
                lv_draw_rect(layer, &p, &a);
            }
            vorher = true;
            vx = x;
            vy = y;
        }
    }
}

static void zeichnen(diagramm_t *d, lv_layer_t *layer, int32_t W)
{
    int32_t ox = 0, oy = 0;

    /* Titel */
    text_zeichnen(layer, d, d->titel_kurz, ox, oy, d->titel_b + 4, LV_TEXT_ALIGN_LEFT, LV_OPA_COVER);

    /* Legende */
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.bg_opa = LV_OPA_COVER;
    r.radius = LV_RADIUS_CIRCLE;
    int32_t punkt = LV_MAX(6, d->zeile / 2);
    int32_t eintrag_vor = punkt + LV_MAX(3, d->zeile / 4);
    for (int i = 0; i < d->lg_anz; i++) {
        r.bg_color = lv_color_hex(reihen_farbe(d, i));
        int32_t x = ox + d->lg_x[i], y = oy + d->lg_y[i] + (d->zeile - punkt) / 2;
        rechteck(layer, &r, x, y, x + punkt - 1, y + punkt - 1);
        text_zeichnen(layer, d, d->lg_kurz[i], x + eintrag_vor, oy + d->lg_y[i], W - d->lg_x[i] - eintrag_vor + 2,
                      LV_TEXT_ALIGN_LEFT, LV_OPA_80);
    }

    /* Gitter und y-Beschriftung */
    lv_draw_rect_dsc_t g;
    lv_draw_rect_dsc_init(&g);
    g.bg_color = lv_obj_get_style_text_color(d->wurzel, 0);
    g.bg_opa = LV_OPA_10;
    for (int i = 0; i < d->ytxt_n && d->ytxt_n >= 2; i++) {
        float v = d->y_min + (d->y_max - d->y_min) * (float)i / (float)(d->ytxt_n - 1);
        int32_t y = oy + y_von(d, v);
        rechteck(layer, &g, ox + d->px, y, ox + d->px + d->pb - 1, y);
        if (d->y_b && !(d->y_nur_ende && i != 0 && i != d->ytxt_n - 1)) {
            text_zeichnen(layer, d, d->ytxt[i], ox, y - d->zeile / 2, d->y_b + 1, LV_TEXT_ALIGN_RIGHT, LV_OPA_60);
        }
    }

    if (!d->gueltig || !d->w || d->n <= 0) {
        int32_t b = text_breite(d->font, "Keine Daten");
        text_zeichnen(layer, d, "Keine Daten", ox + d->px + (d->pb - b) / 2, oy + d->py + (d->ph - d->zeile) / 2,
                      b + 4, LV_TEXT_ALIGN_LEFT, LV_OPA_50);
        return;
    }

    if (d->linie) {
        linien_zeichnen(layer, d, ox, oy);
    } else {
        balken_zeichnen(layer, d, ox, oy);
    }

    /* Zeitachse */
    if (d->zeitachse) {
        int32_t y = oy + d->py + d->ph + 2;
        for (int i = 0; i < d->marken_n; i++) {
            const marke_t *m = &d->marke[i];
            int32_t b = text_breite(d->font, m->t);
            int32_t x = ox + LV_CLAMP(0, m->x - b / 2, W - b);
            text_zeichnen(layer, d, m->t, x, y, b + 4, LV_TEXT_ALIGN_LEFT, LV_OPA_60);
        }
    }
}

/* Alles einmal in das Bild der Wurzel (lv_canvas) zeichnen */
static void rendern(diagramm_t *d)
{
    if (!d->wurzel) {
        return;
    }
    lv_obj_update_layout(d->wurzel);
    int32_t W = lv_obj_get_width(d->wurzel), H = lv_obj_get_height(d->wurzel);
    if (W <= 0 || H <= 0 || !d->font || d->pb <= 0) {
        return;
    }
    if (!d->bild || d->bild->header.w != W || d->bild->header.h != H) {
        lv_draw_buf_t *neu = lv_draw_buf_create(W, H, LV_COLOR_FORMAT_RGB565, LV_STRIDE_AUTO);
        if (!neu) {
            ESP_LOGE(TAG, "kein Speicher fuer Bild %ldx%ld", (long)W, (long)H);
            return;
        }
        lv_canvas_set_draw_buf(d->wurzel, neu);
        if (d->bild) {
            lv_draw_buf_destroy(d->bild);
        }
        d->bild = neu;
    }
    /* Hintergrund = Kachelfarbe (Wurzel liegt in der Innenflaeche, Ecken bleiben frei) */
    lv_obj_t *kachel = lv_obj_get_parent(d->wurzel);
    lv_canvas_fill_bg(d->wurzel, lv_obj_get_style_bg_color(kachel, LV_PART_MAIN), LV_OPA_COVER);
    lv_layer_t layer;
    lv_canvas_init_layer(d->wurzel, &layer);
    zeichnen(d, &layer, W);
    lv_canvas_finish_layer(d->wurzel, &layer);
    lv_obj_invalidate(d->wurzel);
}

/* ------------------------------------------------------------------ Paket */

/* y-Bereich aus den Daten, falls das Paket keinen liefert */
static void y_aus_daten(diagramm_t *d)
{
    float lo = 0, hi = 0;
    for (int i = 0; i < d->n; i++) {
        float pos = 0, neg = 0;
        for (int k = 0; k < d->nr; k++) {
            float v = wert(d, k, i);
            if (isnan(v)) {
                continue;
            }
            if (d->gestapelt && !d->linie) {
                if (v > 0) pos += v; else neg += v;
            } else {
                lo = fminf(lo, v);
                hi = fmaxf(hi, v);
            }
        }
        lo = fminf(lo, neg);
        hi = fmaxf(hi, pos);
    }
    if (hi <= lo) {
        hi = lo + 1;
    }
    d->y_min = lo;
    d->y_max = hi;
    d->ytxt_n = 2;
    snprintf(d->ytxt[0], sizeof(d->ytxt[0]), "%.3g", (double)lo);
    snprintf(d->ytxt[1], sizeof(d->ytxt[1]), "%.3g", (double)hi);
}

void ui_diagramm_paket(void *h, const cJSON *p)
{
    diagramm_t *d = h;
    if (!d || !cJSON_IsObject(p)) {
        return;
    }
    const cJSON *r = cJSON_GetObjectItem(p, "r");
    int nr = cJSON_IsArray(r) ? LV_MIN(cJSON_GetArraySize(r), REIHEN_MAX) : 0;

    int n = 0;
    const cJSON *z = cJSON_GetObjectItem(p, "n");
    if (cJSON_IsNumber(z)) {
        n = (int)z->valuedouble;
    } else {
        for (int k = 0; k < nr; k++) {
            n = LV_MAX(n, cJSON_GetArraySize(cJSON_GetObjectItem(cJSON_GetArrayItem(r, k), "w")));
        }
    }
    n = LV_CLAMP(0, n, WERTE_MAX);

    int bedarf = LV_MAX(1, nr * n);
    if (bedarf > d->w_platz) {
        float *neu = heap_caps_realloc(d->w, bedarf * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!neu) {
            neu = realloc(d->w, bedarf * sizeof(float));
        }
        if (!neu) {
            ESP_LOGE(TAG, "kein Speicher fuer %d Werte", bedarf);
            return;
        }
        d->w = neu;
        d->w_platz = bedarf;
    }
    d->nr = nr;
    d->n = n;
    for (int k = 0; k < nr; k++) {
        const cJSON *wa = cJSON_GetObjectItem(cJSON_GetArrayItem(r, k), "w");
        int i = 0;
        const cJSON *v;
        cJSON_ArrayForEach(v, wa) {
            if (i >= n) {
                break;
            }
            d->w[k * n + i++] = cJSON_IsNumber(v) ? (float)v->valuedouble : NAN;
        }
        for (; i < n; i++) {
            d->w[k * n + i] = NAN;
        }
    }

    z = cJSON_GetObjectItem(p, "t0");
    d->t0 = cJSON_IsNumber(z) ? (int64_t)z->valuedouble : 0;
    z = cJSON_GetObjectItem(p, "dt");
    d->dt = cJSON_IsNumber(z) ? (int32_t)z->valuedouble : 3600;
    if (d->dt <= 0) {
        d->dt = 3600;
    }
    z = cJSON_GetObjectItem(p, "jetzt");
    d->jetzt = cJSON_IsNumber(z) ? LV_CLAMP(-1, (int)z->valuedouble, n - 1) : -1;

    const cJSON *lg = cJSON_GetObjectItem(p, "lg");
    for (int k = 0; k < REIHEN_MAX; k++) {
        const cJSON *t = cJSON_GetArrayItem(lg, k);
        kopieren(d->lg[k], LG_LAENGE, cJSON_IsString(t) ? t->valuestring : "");
    }

    const cJSON *y = cJSON_GetObjectItem(p, "y");
    const cJSON *ymin = cJSON_GetObjectItem(y, "min"), *ymax = cJSON_GetObjectItem(y, "max");
    d->gueltig = true;
    if (cJSON_IsNumber(ymin) && cJSON_IsNumber(ymax) && ymax->valuedouble > ymin->valuedouble) {
        d->y_min = (float)ymin->valuedouble;
        d->y_max = (float)ymax->valuedouble;
        d->ytxt_n = 0;
        const cJSON *t;
        cJSON_ArrayForEach(t, cJSON_GetObjectItem(y, "txt")) {
            if (d->ytxt_n >= YTXT_MAX) {
                break;
            }
            kopieren(d->ytxt[d->ytxt_n++], sizeof(d->ytxt[0]), cJSON_IsString(t) ? t->valuestring : "");
        }
    } else {
        y_aus_daten(d);
    }
    aufteilen(d);
}

/* ------------------------------------------------------------------ Lebensdauer */

static void wurzel_groesse(lv_event_t *ev)
{
    aufteilen(lv_event_get_user_data(ev));
}

static void wurzel_geloescht(lv_event_t *ev)
{
    diagramm_t *d = lv_event_get_user_data(ev);
    d->wurzel = NULL;
    if (d->bild) {
        lv_draw_buf_destroy(d->bild);
        d->bild = NULL;
    }
}

void *ui_diagramm_erzeugen(lv_obj_t *kachel, const cJSON *kachel_cfg)
{
    if (!kachel) {
        return NULL;
    }
    diagramm_t *d = heap_caps_calloc(1, sizeof(diagramm_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!d) {
        d = calloc(1, sizeof(diagramm_t));
    }
    if (!d) {
        ESP_LOGE(TAG, "kein Speicher");
        return NULL;
    }

    const cJSON *dj = cJSON_GetObjectItem(kachel_cfg, "diagramm");
    const char *art = text_aus(dj, "art");
    if (!art[0]) {
        art = text_aus(kachel_cfg, "typ");
    }
    d->linie = strcmp(art, "linie") == 0;
    d->gestapelt = !d->linie && wahr_aus(dj, "gestapelt", false);
    d->legende = wahr_aus(dj, "legende", true);
    kopieren(d->titel, sizeof(d->titel), text_aus(kachel_cfg, "text"));
    d->jetzt = -1;

    const cJSON *ro;
    cJSON_ArrayForEach(ro, cJSON_GetObjectItem(dj, "reihen")) {
        if (d->cfg_n >= REIHEN_MAX) {
            break;
        }
        d->farbe[d->cfg_n] = farbe_aus(ro, "f", STANDARD_FARBE[d->cfg_n]);
        kopieren(d->name[d->cfg_n], sizeof(d->name[0]), text_aus(ro, "n"));
        d->cfg_n++;
    }

    /* Wurzel: fuellt die Innenflaeche der Kachel, ausserhalb des Kachel-Layouts */
    lv_obj_t *w = lv_canvas_create(kachel);
    lv_obj_add_flag(w, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_remove_flag(w, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(w, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(w, 0, 0);
    lv_obj_set_size(w, lv_pct(100), lv_pct(100));
    d->wurzel = w;

    lv_obj_add_event_cb(w, wurzel_groesse, LV_EVENT_SIZE_CHANGED, d);
    lv_obj_add_event_cb(w, wurzel_geloescht, LV_EVENT_DELETE, d);

    /* Groesse evtl. schon bekannt, sonst folgt LV_EVENT_SIZE_CHANGED */
    lv_obj_update_layout(w);
    aufteilen(d);
    return d;
}

void ui_diagramm_freigeben(void *h)
{
    diagramm_t *d = h;
    if (!d) {
        return;
    }
    if (d->wurzel) {
        lv_obj_delete(d->wurzel);   /* loest wurzel_geloescht aus (gibt das Bild frei) */
    }
    if (d->bild) {
        lv_draw_buf_destroy(d->bild);
    }
    heap_caps_free(d->w);
    heap_caps_free(d);
}
