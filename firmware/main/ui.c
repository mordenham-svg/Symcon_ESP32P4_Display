/*
 * Oberflaeche, aufgebaut aus der Konfiguration des Symcon-Moduls.
 *
 *  - mehrere Seiten (Wischen), jede mit eigenem Raster 2x2 .. 8x8
 *  - Kacheltypen: schalter, anzeige, taster, dimmer, frei, kalender,
 *    energie (ui_energie.c), balken/linie (ui_diagramm.c), kamera (ui_kamera.c),
 *    spotify (ui_spotify.c), spotify_fav (wie taster), werte (bis 4 Werte,
 *    docs/schnittstelle-kacheln-5.md), wetter (ui_wetter.c, docs/schnittstelle-kacheln-6.md),
 *    rollo, heizung (ui_heizung.c) und seite (docs/schnittstelle-kacheln-7.md);
 *    unbekannte Typen wie anzeige
 *  - Kacheln koennen mehrere Zellen ueberspannen (b, h)
 *  - optional: Zeile 2 (z2), Inline-Trend (trend), Farbe/Symbol aus Zustandsregeln
 *    (Felder f/s im Wert-Paket), siehe docs/schnittstelle-kacheln-2.md
 *  - Kopfzeile nach config "kopf" (docs/schnittstelle-kacheln-3.md 4.2)
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include "ui.h"
#include "ui_energie.h"
#include "ui_diagramm.h"
#include "ui_kamera.h"
#include "ui_spotify.h"
#include "ui_wetter.h"
#include "ui_heizung.h"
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

typedef enum {
    KT_SCHALTER, KT_ANZEIGE, KT_TASTER, KT_DIMMER,
    KT_FREI,        /* wie anzeige, Tippen -> aktion nur mit "tap" */
    KT_KALENDER,    /* Termine aus <topic>/kalender/<id> */
    KT_ENERGIE,     /* "energie", Inhalt in ui_energie.c */
    KT_DIAGRAMM,    /* "balken" und "linie", Inhalt in ui_diagramm.c */
    KT_KAMERA,      /* "kamera", Inhalt in ui_kamera.c */
    KT_SPOTIFY,     /* "spotify", Inhalt in ui_spotify.c */
    KT_SPOTIFY_FAV, /* "spotify_fav": wie taster (aktion "1"), "an" = Favorit spielt */
    KT_WERTE,       /* "werte": bis 4 Werte mit Namen aus <topic>/werte/<id> */
    KT_WETTER,      /* "wetter": jetzt + Vorhersage aus <topic>/wetter/<id>, Inhalt in ui_wetter.c */
    KT_ROLLO,       /* "rollo": Zustand aus wert/<id>, Tasten hoch/runter -> aktion "hoch"/"runter" */
    KT_HEIZUNG,     /* "heizung": Soll/Ist aus <topic>/heizung/<id>, Drehregler, Inhalt in ui_heizung.c */
    KT_SEITE,       /* "seite": wie taster, Tippen wechselt auf die Seite "ziel" */
} kachel_typ_t;

/* Werte-Kachel: hoechstens 4 Reihen, Text je Wert wie von Symcon formatiert */
#define WERTE_MAX 4
#define WERTE_TXT 64

/* Typen, deren Inhalt ein eigenes Modul nach dem Layout erzeugt */
#define INHALT_MODUL(t) ((t) == KT_ENERGIE || (t) == KT_DIAGRAMM || (t) == KT_KAMERA || (t) == KT_SPOTIFY \
                         || (t) == KT_WETTER || (t) == KT_HEIZUNG)

/* Inline-Trend: 48 Werte 0..1000 aus <topic>/trend/<id> */
#define TREND_N 48
typedef struct {
    int16_t p[TREND_N];
    int n;                          /* 0 = noch keine Daten */
    lv_point_precise_t pkt[TREND_N];/* Punkte der Linie (muessen bestehen bleiben) */
} trend_t;

typedef struct {
    lv_obj_t *obj;
    lv_obj_t *wert_lbl;
    lv_obj_t *text_lbl;
    lv_obj_t *icon_lbl;     /* immer vorhanden (ausser Kalender/Energie), leer = versteckt */
    lv_obj_t *z2_lbl;       /* Zeile 2, NULL = keine */
    lv_obj_t *trend_linie;  /* NULL = kein Trend */
    trend_t  *trend;        /* malloc, beim Neuaufbau freigeben */
    lv_obj_t *kal_box;      /* Kalender: Liste der Termine */
    void     *griff;        /* aus ui_energie/_diagramm/_kamera/_spotify/_wetter_erzeugen() */
    lv_obj_t *werte_lbl[WERTE_MAX]; /* Werte: Label je belegter Reihe */
    uint8_t   werte_n;      /* Werte: Anzahl belegter Reihen (0..4) */
    bool      steuerbar;    /* Rollo: Tasten bedienbar, sonst ausgegraut */
    int8_t    ziel;         /* Seite: Index der Zielseite, -1 = ungueltig */
    const lv_font_t *f_icon, *f_wert;   /* Rollo: Schriftstufen der Seite (Aufbau nach dem Layout) */
    const cJSON *cfg;       /* nur waehrend des Aufbaus gueltig */
    kachel_typ_t typ;
    bool tap;               /* frei: Tippen sendet aktion */
    uint8_t b, h;           /* Groesse in Zellen */
    uint32_t farbe, farbe_an;
    uint32_t bg;            /* aktuell gezeichnete Kachelfarbe */
    float min, max;
    int text_max;          /* groesste Schrift fuer die Beschriftung (px) */
    char sym[5], sym_an[5];/* Symbol normal / aktiv (UTF-8), leer = nicht gesetzt */
    char text[96];          /* bis 47 Zeichen UTF-8 (Editor-Grenze) */
} kachel_t;

typedef struct {
    char t[128];        /* Zustandstext, mit Regeltext evtl. laenger als 47 Zeichen */
    bool an;
    float v;
    bool gueltig;
    int32_t f;          /* Farbe aus Zustandsregel, -1 = Farbe aus config */
    char s[5];          /* Symbol aus Zustandsregel (UTF-8), leer = aus config */
} wert_t;

static kachel_t *s_k;          /* MAX_ID Eintraege, Index = Kachel-ID */
static wert_t   *s_wert;       /* letzter Wert je ID (kommt evtl. vor der Konfiguration) */
static int32_t  *s_dsc[MAX_SEITEN * 2];
/* letztes Paket je Werte-Kachel (kommt evtl. vor der Konfiguration und
 * ueberlebt den Neuaufbau); erst beim ersten Paket angelegt */
typedef struct {
    char w[WERTE_MAX][WERTE_TXT];
    uint8_t n;          /* Anzahl empfangener Werte */
} werte_txt_t;
static werte_txt_t *s_werte_txt[MAX_ID];
/* letztes Paket je Wetter-Kachel (Kopie, aus demselben Grund wie oben; das Modul
 * sendet unveraenderte Pakete nicht erneut) */
static cJSON *s_wetter_paket[MAX_ID];
/* letztes Paket je Heizungs-Kachel (Kopie, wie bei wetter) */
static cJSON *s_heizung_paket[MAX_ID];
static lv_obj_t *s_tv;                /* Seiten (Tileview), NULL = noch keine */
static int       s_seiten_n;          /* Anzahl Seiten */
static const cJSON *s_aufbau_seiten;  /* nur waehrend des Aufbaus: config "seiten" */
/* Kopfzeile rechts: Temperatur, Text, Datum, Uhrzeit, WLAN (eine je Seite + Wartebildschirm) */
typedef struct {
    lv_obj_t *temp, *text, *datum, *zeit, *wlan;
} kopf_t;
/* Schalter aus config "kopf" (4.2); ohne "kopf": Titel, Temperatur, Uhr, WLAN */
typedef struct {
    bool zeigen, titel, temp, uhr, sek, datum, wtag, wlan, text;
} kopf_cfg_t;
static const kopf_cfg_t KOPF_STANDARD = {
    .zeigen = true, .titel = true, .temp = true, .uhr = true, .wlan = true,
};
static kopf_cfg_t s_kopf_cfg = {
    .zeigen = true, .titel = true, .temp = true, .uhr = true, .wlan = true,
};
static kopf_t    s_kopf[MAX_SEITEN + 1];
static int       s_kopf_anzahl;
static char      s_temp[48];          /* vom Symcon-Modul, "" = keine */
static char      s_kopf_text[96];     /* freier Text aus <topic>/kopf, "" = keiner */
static char      s_zeit[12];          /* "HH:MM" bzw. "HH:MM:SS", "" = noch unbekannt */
static char      s_datum[24];      /* "Mo 08.12." je nach Schaltern, "" = keins */
static lv_timer_t *s_sek_timer;       /* nur bei Uhr mit Sekunden */
static lv_indev_t *s_halten_indev;    /* ohne Kopfzeile: 3 s Halten oben */
static lv_timer_t *s_halten_timer;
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
    /* Seite: 20 px Rand oben/unten, Kopfzeile ca. 70 px (falls gezeigt), Abstaende im Raster */
    int abstand = spalten > 5 || zeilen > 5 ? 8 : 16;
    int32_t kopf_h = s_kopf_cfg.zeigen ? 70 : 0;
    int32_t zelle_h = (scr_h - 40 - kopf_h - (zeilen - 1) * abstand) / zeilen;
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
    /* Platz, den Zeile 2, Symbol und Zustand brauchen (versteckte zaehlen nicht) */
    int32_t abstand = lv_obj_get_style_pad_row(k->obj, 0);
    lv_obj_t *andere[] = {k->z2_lbl, k->icon_lbl, k->wert_lbl};
    for (size_t i = 0; i < sizeof(andere) / sizeof(andere[0]); i++) {
        if (andere[i] && !lv_obj_has_flag(andere[i], LV_OBJ_FLAG_HIDDEN)) {
            h -= lv_font_get_line_height(lv_obj_get_style_text_font(andere[i], 0)) + abstand;
        }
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

/* kleinere Schriftstufe (Zeile 2, Kalender): erste Stufe <= px, mindestens 14 */
static int stufe_bis(int px)
{
    int anzahl = sizeof(TEXT_STUFEN) / sizeof(TEXT_STUFEN[0]);
    for (int i = 0; i < anzahl; i++) {
        if (TEXT_STUFEN[i] <= px) {
            return TEXT_STUFEN[i];
        }
    }
    return TEXT_STUFEN[anzahl - 1];
}

static void sichtbar(lv_obj_t *o, bool ja)
{
    if (ja) {
        lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
}

/* ------------------------------------------------------------------ Trend */

/*
 * Linie ueber die volle Inhaltsbreite im unteren Drittel der Kachel.
 * Die Linie liegt ausserhalb des Flex-Layouts als erstes Kind (also hinter
 * Beschriftung und Wert); Koordinaten relativ zum Inhaltsbereich.
 */
static void trend_zeichnen(kachel_t *k)
{
    if (!k->trend_linie || !k->trend) {
        return;
    }
    trend_t *tr = k->trend;
    int32_t b = lv_obj_get_content_width(k->obj);
    int32_t h = lv_obj_get_content_height(k->obj);
    if (tr->n < 2 || b <= 0 || h <= 0) {
        sichtbar(k->trend_linie, false);
        return;
    }
    int32_t lw = lv_obj_get_style_line_width(k->trend_linie, 0);
    int32_t drittel = h / 3 - lw;
    if (drittel < 1) {
        drittel = 1;
    }
    int32_t unten = h - 1 - lw / 2;
    for (int i = 0; i < tr->n; i++) {
        tr->pkt[i].x = (lv_value_precise_t)(i * (b - 1) / (tr->n - 1));
        tr->pkt[i].y = (lv_value_precise_t)(unten - tr->p[i] * drittel / 1000);
    }
    lv_obj_set_pos(k->trend_linie, 0, 0);
    lv_obj_set_size(k->trend_linie, b, h);
    lv_line_set_points(k->trend_linie, tr->pkt, (uint32_t)tr->n);
    sichtbar(k->trend_linie, true);
}

static void kachel_groesse_event(lv_event_t *e)
{
    int id = (int)(intptr_t)lv_event_get_user_data(e);
    text_einpassen(&s_k[id]);
    trend_zeichnen(&s_k[id]);
}

/* ------------------------------------------------------------------ Kacheln */

static void kachel_darstellen(int id)
{
    kachel_t *k = &s_k[id];
    if (!k->obj) {
        return;
    }
    const wert_t *w = &s_wert[id];
    bool aktiv = w->gueltig && w->an
              && (k->typ == KT_SCHALTER || k->typ == KT_DIMMER || k->typ == KT_SPOTIFY_FAV);
    uint32_t bg = aktiv ? k->farbe_an : k->farbe;
    if (w->gueltig && w->f >= 0) {
        bg = (uint32_t)w->f & 0xffffff;   /* Farbe aus Zustandsregel */
    }
    k->bg = bg;
    lv_color_t tf = text_farbe_fuer(bg);
    lv_obj_set_style_bg_color(k->obj, lv_color_hex(bg), 0);
    lv_obj_set_style_text_color(k->obj, tf, 0);
    if (k->trend_linie) {
        lv_obj_set_style_line_color(k->trend_linie, tf, 0);
    }
    bool neu_einpassen = false;
    if (k->icon_lbl) {
        /* Symbol aktiv, wenn der Zustand "an" ist (z. B. Bool true);
         * ein Symbol aus der Zustandsregel hat Vorrang */
        bool an = w->gueltig && w->an;
        const char *sym = (an && k->sym_an[0]) ? k->sym_an : (k->sym[0] ? k->sym : k->sym_an);
        if (w->gueltig && w->s[0]) {
            sym = w->s;
        }
        if (strcmp(lv_label_get_text(k->icon_lbl), sym) != 0) {
            lv_label_set_text(k->icon_lbl, sym);
        }
        bool zeigen = sym[0] != 0;
        if (zeigen == lv_obj_has_flag(k->icon_lbl, LV_OBJ_FLAG_HIDDEN)) {
            sichtbar(k->icon_lbl, zeigen);
            neu_einpassen = true;
        }
    }
    if (k->wert_lbl) {
        char t[sizeof(w->t)];
        /* Rollo ohne Wert: "–" (docs/schnittstelle-kacheln-7.md 2.1) */
        text_anpassen(t, sizeof(t), w->gueltig ? w->t : k->typ == KT_ROLLO ? "–" : "--");
        lv_label_set_text(k->wert_lbl, t);
        /* frei ohne Variable bekommt keinen Wert: dann keine Zeile "--" */
        if (k->typ == KT_FREI) {
            bool zeigen = w->gueltig;
            if (zeigen == lv_obj_has_flag(k->wert_lbl, LV_OBJ_FLAG_HIDDEN)) {
                sichtbar(k->wert_lbl, zeigen);
                neu_einpassen = true;
            }
        }
    }
    if (neu_einpassen) {
        text_einpassen(k);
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

/* Kurzes Aufleuchten (Rollo-Tasten, Seite): Zustand CHECKED traegt die
 * Akzentfarbe; eine Animation ohne Wirkung nimmt ihn nach AUFLEUCHTEN_MS
 * wieder weg. Die Animation haengt am Objekt und endet mit ihm. */
#define AUFLEUCHTEN_MS 250

static void aufleuchten_nichts(void *var, int32_t v)
{
    (void)var;
    (void)v;
}

static void aufleuchten_ende(lv_anim_t *a)
{
    lv_obj_remove_state(lv_anim_get_user_data(a), LV_STATE_CHECKED);
}

static void aufleuchten(lv_obj_t *o)
{
    lv_anim_delete(o, aufleuchten_nichts);
    lv_obj_add_state(o, LV_STATE_CHECKED);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, o);
    lv_anim_set_user_data(&a, o);
    lv_anim_set_exec_cb(&a, aufleuchten_nichts);
    lv_anim_set_values(&a, 0, 1);
    lv_anim_set_duration(&a, AUFLEUCHTEN_MS);
    lv_anim_set_completed_cb(&a, aufleuchten_ende);
    lv_anim_start(&a);
}

/* Akzentfarbe fuer das Aufleuchten (und den gedrueckten Zustand) */
static void aufleuchten_stil(lv_obj_t *o, uint32_t akzent)
{
    lv_obj_set_style_bg_color(o, lv_color_hex(akzent), LV_STATE_CHECKED);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, LV_STATE_CHECKED);
    lv_obj_set_style_text_color(o, text_farbe_fuer(akzent), LV_STATE_CHECKED);
}

/* Gehe zu Seite: animiert wie beim Wischen (SCROLL_BEGIN/END -> seiten_wischen) */
static void seite_wechseln(int ziel)
{
    if (!s_tv || ziel < 0 || ziel >= s_seiten_n) {
        return;   /* ungueltiges Ziel: nichts */
    }
    ESP_LOGI(TAG, "Seite %d", ziel);
    lv_tileview_set_tile_by_index(s_tv, (uint32_t)ziel, 0, LV_ANIM_ON);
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
    case KT_SPOTIFY_FAV:   /* Modul spielt den Favoriten bzw. pausiert */
        mqtt_aktion(id, "1");
        break;
    case KT_SEITE:
        aufleuchten(k->obj);
        seite_wechseln(k->ziel);
        break;
    case KT_FREI:
    case KT_ENERGIE:    /* energie.umschalten: Modul wechselt den Modus */
        if (k->tap) {
            mqtt_aktion(id, "1");   /* Modul startet das Skript */
        }
        break;
    default:
        break;
    }
}

/* einzeiliges Label, zu langer Text endet mit "..." */
static lv_obj_t *label_einzeilig(lv_obj_t *eltern, const lv_font_t *f, const char *t, int zeilen)
{
    lv_obj_t *l = lv_label_create(eltern);
    lv_obj_set_style_text_font(l, f, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_height(l, lv_font_get_line_height(f) * zeilen);
    lv_label_set_text(l, t);
    return l;
}

/* Zeile 2 (config "z2"): kleine Schrift unter der Beschriftung */
static void z2_erstellen(kachel_t *k, const cJSON *kj, schriften_t f)
{
    const char *z2 = text(kj, "z2");
    if (!z2[0]) {
        return;
    }
    char t[192];   /* 47 Zeichen UTF-8 */
    text_anpassen(t, sizeof(t), z2);
    k->z2_lbl = label_einzeilig(k->obj, schrift_text(stufe_bis(f.text_max * 55 / 100)), t, 1);
    lv_obj_set_width(k->z2_lbl, lv_pct(100));
    lv_obj_set_style_text_align(k->z2_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_opa(k->z2_lbl, LV_OPA_80, 0);
}

/* ------------------------------------------------------------------ Kalender */

/* unsichtbarer Behaelter, nimmt keine Beruehrung an (Wischen geht an die Seite) */
static lv_obj_t *behaelter(lv_obj_t *eltern)
{
    lv_obj_t *o = lv_obj_create(eltern);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static void kalender_erstellen(kachel_t *k, schriften_t f)
{
    lv_obj_t *o = k->obj;
    lv_obj_set_style_pad_all(o, 12, 0);
    lv_obj_set_flex_flow(o, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(o, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    if (k->text[0]) {
        char t[96];
        text_anpassen(t, sizeof(t), k->text);
        lv_obj_t *l = label_einzeilig(o, schrift_text(stufe_bis(f.text_max * 60 / 100)), t, 1);
        lv_obj_set_width(l, lv_pct(100));
        lv_obj_set_style_text_opa(l, LV_OPA_80, 0);
    }
    z2_erstellen(k, k->cfg, f);
    if (k->z2_lbl) {
        lv_obj_set_style_text_align(k->z2_lbl, LV_TEXT_ALIGN_LEFT, 0);
    }
    k->kal_box = behaelter(o);
    lv_obj_set_width(k->kal_box, lv_pct(100));
    lv_obj_set_flex_grow(k->kal_box, 1);
    lv_obj_set_flex_flow(k->kal_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(k->kal_box, 2, 0);
    /* bis zum ersten Paket */
    lv_obj_t *l = label_einzeilig(k->kal_box, schrift_text(stufe_bis(f.text_max * 60 / 100)), "--", 1);
    lv_obj_set_width(l, lv_pct(100));
}

static const char *const WOCHENTAG[] = {"So", "Mo", "Di", "Mi", "Do", "Fr", "Sa"};

static bool gleicher_tag(const struct tm *a, const struct tm *b)
{
    return a->tm_year == b->tm_year && a->tm_yday == b->tm_yday;
}

/* "Heute", "Morgen" oder "Mi 10.12." (Ortszeit, TZ ist per zeit.c gesetzt) */
static void tag_name(char *out, size_t n, const struct tm *d, const struct tm *heute, const struct tm *morgen)
{
    if (gleicher_tag(d, heute)) {
        strlcpy(out, "Heute", n);
    } else if (gleicher_tag(d, morgen)) {
        strlcpy(out, "Morgen", n);
    } else {
        snprintf(out, n, "%s %d.%d.", WOCHENTAG[d->tm_wday % 7], d->tm_mday, d->tm_mon + 1);
    }
}

/* Zeile mit Farbpunkt und Text */
static void kalender_zeile(lv_obj_t *box, const lv_font_t *f, uint32_t farbe, const char *t)
{
    lv_obj_t *z = behaelter(box);
    lv_obj_set_size(z, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(z, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(z, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    int32_t zeile = lv_font_get_line_height(f);
    lv_obj_set_style_pad_column(z, zeile / 3, 0);

    lv_obj_t *punkt = behaelter(z);
    int32_t d = zeile / 3 < 8 ? 8 : zeile / 3;
    lv_obj_set_size(punkt, d, d);
    lv_obj_set_style_radius(punkt, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(punkt, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(punkt, lv_color_hex(farbe), 0);

    lv_obj_t *l = label_einzeilig(z, f, t, 1);
    lv_obj_set_flex_grow(l, 1);
}

static void kalender_zeichnen(kachel_t *k, const cJSON *paket)
{
    lv_obj_clean(k->kal_box);
    const lv_font_t *fz = schrift_text(stufe_bis(k->text_max * 60 / 100));   /* Termine */
    const lv_font_t *fk = schrift_text(stufe_bis(k->text_max * 50 / 100));   /* Tage */
    bool kompakt = k->b == 1 && k->h == 1;
    /* Farbpunkt ohne Kalenderfarbe: wie der Text */
    uint32_t standard = lv_color_to_u32(text_farbe_fuer(k->bg)) & 0xffffff;

    time_t jetzt = time(NULL);
    struct tm heute, morgen, m;
    localtime_r(&jetzt, &heute);
    m = heute;
    m.tm_mday += 1;
    m.tm_hour = 12;
    m.tm_min = m.tm_sec = 0;
    m.tm_isdst = -1;
    time_t mt = mktime(&m);
    localtime_r(&mt, &morgen);

    int anzahl = 0, letzter_tag = -1;
    const cJSON *t;
    cJSON_ArrayForEach(t, cJSON_GetObjectItem(paket, "t")) {
        const cJSON *sj = cJSON_GetObjectItem(t, "s"), *ej = cJSON_GetObjectItem(t, "e");
        if (!cJSON_IsNumber(sj)) {
            continue;
        }
        time_t s = (time_t)sj->valuedouble;
        time_t e = cJSON_IsNumber(ej) ? (time_t)ej->valuedouble : s;
        if (e > s && e <= jetzt) {
            continue;   /* schon vorbei (Paket aelter als der Termin) */
        }
        bool g = cJSON_IsTrue(cJSON_GetObjectItem(t, "g"));
        const cJSON *fj = cJSON_GetObjectItem(t, "f");
        uint32_t farbe = cJSON_IsNumber(fj) && fj->valuedouble >= 0 ? (uint32_t)fj->valuedouble & 0xffffff : standard;

        /* Tag per localtime_r(s); ganztaegig: s = 00:00 Ortszeit, e = 00:00
         * des Folgetags (exklusiv). Laufende Termine stehen unter "Heute". */
        time_t tag_t = s < jetzt ? jetzt : s;
        struct tm d, st;
        localtime_r(&tag_t, &d);
        localtime_r(&s, &st);
        char tag[40], zeit[24];
        tag_name(tag, sizeof(tag), &d, &heute, &morgen);
        if (g) {
            strlcpy(zeit, "ganztägig", sizeof(zeit));
        } else if (s < jetzt && !gleicher_tag(&st, &heute)) {
            /* seit gestern o. frueher: Ende zeigen */
            struct tm et;
            localtime_r(&e, &et);
            if (gleicher_tag(&et, &heute)) {
                strftime(zeit, sizeof(zeit), "bis %H:%M", &et);
            } else {
                strlcpy(zeit, "läuft", sizeof(zeit));
            }
        } else {
            strftime(zeit, sizeof(zeit), "%H:%M", &st);
        }
        char titel[192];
        text_anpassen(titel, sizeof(titel), text(t, "ti"));

        char z[256];
        if (kompakt) {
            /* 1 x 1: nur der naechste Termin, Titel bis zwei Zeilen */
            snprintf(z, sizeof(z), "%s %s", tag, zeit);
            kalender_zeile(k->kal_box, fk, farbe, z);
            lv_obj_t *l = label_einzeilig(k->kal_box, fz, titel, 2);
            lv_obj_set_width(l, lv_pct(100));
            anzahl++;
            break;
        }
        int schluessel = d.tm_year * 400 + d.tm_yday;
        if (schluessel != letzter_tag) {
            letzter_tag = schluessel;
            lv_obj_t *l = label_einzeilig(k->kal_box, fk, tag, 1);
            lv_obj_set_width(l, lv_pct(100));
            lv_obj_set_style_text_opa(l, LV_OPA_70, 0);
            if (anzahl > 0) {
                lv_obj_set_style_margin_top(l, lv_font_get_line_height(fk) / 3, 0);
            }
        }
        snprintf(z, sizeof(z), "%s  %s", zeit, titel);
        kalender_zeile(k->kal_box, fz, farbe, z);
        anzahl++;
    }
    if (anzahl == 0) {
        lv_obj_t *l = label_einzeilig(k->kal_box, fz, "Keine Termine", 1);
        lv_obj_set_width(l, lv_pct(100));
        lv_obj_set_style_text_opa(l, LV_OPA_70, 0);
    }
}

/* ------------------------------------------------------------------ Werte */

/*
 * Werte-Kachel (docs/schnittstelle-kacheln-5.md 5): Ueberschrift klein oben,
 * darunter bis 4 Reihen "Name + Wert". Aufbau einmal nach dem Layout (Groesse
 * bekannt), danach aendern Pakete nur noch Label-Texte: keine Timer, keine
 * Eigenzeichnung, beim Wischen kostet die Kachel nichts.
 */

/* Beispielbreite fuer die Schriftwahl (Werte kommen erst spaeter) */
#define WERTE_MUSTER "21,5 °C"
#define WERTE_LUECKE 12     /* Abstand zwischen den Spalten bzw. Name und Wert */

static const int32_t WERTE_GRID_SP[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
static const int32_t WERTE_GRID_ZE[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};

static const lv_font_t *werte_name_schrift(int wert_px)
{
    return schrift_text(stufe_bis(wert_px * 55 / 100));
}

static void werte_anzeigen(int id)
{
    kachel_t *k = &s_k[id];
    const werte_txt_t *c = s_werte_txt[id];
    for (int i = 0; i < k->werte_n; i++) {
        if (!k->werte_lbl[i]) {
            continue;
        }
        const char *t = c && i < c->n && c->w[i][0] ? c->w[i] : "–";
        if (strcmp(lv_label_get_text(k->werte_lbl[i]), t) != 0) {
            lv_label_set_text(k->werte_lbl[i], t);
        }
    }
}

/* Farbe aus config: Zahl 0xRRGGBB oder "#rrggbb", -1 = Standard */
static int32_t werte_farbe(const cJSON *r)
{
    const cJSON *f = cJSON_GetObjectItem(r, "f");
    if (cJSON_IsNumber(f) && f->valuedouble >= 0) {
        return (int32_t)((uint32_t)f->valuedouble & 0xffffff);
    }
    if (cJSON_IsString(f) && f->valuestring[0] == '#') {
        return (int32_t)(strtoul(f->valuestring + 1, NULL, 16) & 0xffffff);
    }
    return -1;
}

/* eine Reihe: Name (mit Symbol) darueber bzw. links, Wert darunter bzw. rechts */
static void werte_reihe(kachel_t *k, int i, lv_obj_t *eltern, const cJSON *r,
                        const lv_font_t *fn, const lv_font_t *fw, int fn_px, bool neben, int32_t breite)
{
    lv_obj_t *reihe = behaelter(eltern);
    lv_obj_set_width(reihe, lv_pct(100));
    lv_obj_set_height(reihe, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(reihe, neben ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(reihe, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_column(reihe, WERTE_LUECKE, 0);

    /* Name mit Symbol davor, 70 % Deckkraft */
    lv_obj_t *kopf = behaelter(reihe);
    lv_obj_set_height(kopf, lv_font_get_line_height(fn));
    if (neben) {
        lv_obj_set_flex_grow(kopf, 1);
    } else {
        lv_obj_set_width(kopf, lv_pct(100));
    }
    lv_obj_set_flex_flow(kopf, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(kopf, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(kopf, fn_px / 3, 0);
    lv_obj_set_style_text_opa(kopf, LV_OPA_70, 0);
    char sym[5];
    if (schrift_symbol_utf8(text(r, "s"), sym)) {
        lv_obj_t *s = lv_label_create(kopf);
        lv_obj_set_style_text_font(s, schrift_symbol(fn_px), 0);
        lv_label_set_text(s, sym);
    }
    char name[96];
    text_anpassen(name, sizeof(name), text(r, "n"));
    lv_obj_t *nl = label_einzeilig(kopf, fn, name, 1);
    lv_obj_set_flex_grow(nl, 1);

    /* Wert gross; zu lang -> "..." */
    lv_obj_t *w = label_einzeilig(reihe, fw, "–", 1);
    if (neben) {
        /* rechtsbuendig, hoechstens 65 % der Reihe, der Name bekommt den Rest */
        lv_obj_set_width(w, LV_SIZE_CONTENT);
        lv_obj_set_style_max_width(w, breite * 65 / 100, 0);
        lv_obj_set_style_text_align(w, LV_TEXT_ALIGN_RIGHT, 0);
    } else {
        lv_obj_set_width(w, lv_pct(100));
    }
    int32_t f = werte_farbe(r);
    if (f >= 0) {
        lv_obj_set_style_text_color(w, lv_color_hex((uint32_t)f), 0);
    }
    k->werte_lbl[i] = w;
}

/*
 * Nach dem Layout (Inhaltsgroesse bekannt): Anordnung und Schriftstufen waehlen,
 * so dass alles ohne Rollen passt.
 *  - Kachel breiter als hoch (Felder b > h) und n >= 3: 2 Spalten x 2 Zeilen,
 *    sonst untereinander
 *  - je Reihe Name ueber dem Wert ("unter") oder Name links, Wert rechts ("neben");
 *    1x1 immer "neben"
 *  - Wertschrift: groesste Stufe <= text_max, bei der Zeilenhoehe und ein
 *    typischer Wert (WERTE_MUSTER) in die Zelle passen
 */
static void werte_aufbauen(kachel_t *k, int id)
{
    lv_obj_t *o = k->obj;
    const cJSON *reihen = cJSON_GetObjectItem(cJSON_GetObjectItem(k->cfg, "werte"), "r");
    int n = cJSON_IsArray(reihen) ? cJSON_GetArraySize(reihen) : 0;
    n = n > WERTE_MAX ? WERTE_MAX : n;
    k->werte_n = (uint8_t)n;

    int32_t b = lv_obj_get_content_width(o);
    int32_t h = lv_obj_get_content_height(o);
    int32_t abstand = lv_obj_get_style_pad_row(o, 0);

    /* Ueberschrift wie beim Kalender */
    const lv_font_t *fu = schrift_text(stufe_bis(k->text_max * 60 / 100));
    if (k->text[0]) {
        char t[96];
        text_anpassen(t, sizeof(t), k->text);
        lv_obj_t *l = label_einzeilig(o, fu, t, 1);
        lv_obj_set_width(l, lv_pct(100));
        lv_obj_set_style_text_opa(l, LV_OPA_80, 0);
        h -= lv_font_get_line_height(fu) + abstand;
    }
    if (n == 0) {
        lv_obj_t *l = label_einzeilig(o, fu, "Keine Werte", 1);
        lv_obj_set_width(l, lv_pct(100));
        lv_obj_set_style_text_opa(l, LV_OPA_70, 0);
        return;
    }

    bool kompakt = k->b == 1 && k->h == 1;
    /* "breiter als hoch" nach Kachelfeldern (b > h aus config), wie die Editor-Vorschau */
    int spalten = (k->b > k->h && n >= 3) ? 2 : 1;
    int zeilen = spalten == 2 ? 2 : n;
    int32_t zb = (b - (spalten - 1) * WERTE_LUECKE) / spalten;
    int32_t zh = (h - (zeilen - 1) * 4) / zeilen;

    int stufen = sizeof(TEXT_STUFEN) / sizeof(TEXT_STUFEN[0]);
    int wahl = TEXT_STUFEN[stufen - 1];
    bool neben = kompakt;
    for (int i = 0; i < stufen; i++) {
        int px = TEXT_STUFEN[i];
        if (px > k->text_max) {
            continue;
        }
        const lv_font_t *fw = schrift_text(px);
        const lv_font_t *fn = werte_name_schrift(px);
        int32_t lw = lv_font_get_line_height(fw), ln = lv_font_get_line_height(fn);
        lv_point_t g;
        lv_text_get_size(&g, WERTE_MUSTER, fw, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        bool unter_ok = !kompakt && ln + lw <= zh && g.x <= zb;
        bool neben_ok = (lw > ln ? lw : ln) <= zh && g.x <= zb * 60 / 100;
        if (unter_ok || neben_ok) {
            wahl = px;
            /* passt beides: sehr breite Zellen nebeneinander, sonst untereinander */
            neben = unter_ok && neben_ok ? zb >= 3 * zh : neben_ok;
            break;
        }
    }
    const lv_font_t *fw = schrift_text(wahl);
    int fn_px = stufe_bis(wahl * 55 / 100);
    const lv_font_t *fn = schrift_text(fn_px);

    lv_obj_t *feld = behaelter(o);
    lv_obj_set_width(feld, lv_pct(100));
    lv_obj_set_flex_grow(feld, 1);
    if (spalten == 2) {
        lv_obj_set_grid_dsc_array(feld, WERTE_GRID_SP, WERTE_GRID_ZE);
        lv_obj_set_style_pad_column(feld, WERTE_LUECKE, 0);
        lv_obj_set_style_pad_row(feld, 4, 0);
    } else {
        lv_obj_set_flex_flow(feld, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(feld, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    }
    int i = 0;
    const cJSON *r;
    cJSON_ArrayForEach(r, reihen) {
        if (i >= n) {
            break;
        }
        lv_obj_t *eltern = feld;
        if (spalten == 2) {
            /* Zelle: Reihe senkrecht mittig */
            eltern = behaelter(feld);
            lv_obj_set_grid_cell(eltern, LV_GRID_ALIGN_STRETCH, i % 2, 1, LV_GRID_ALIGN_STRETCH, i / 2, 1);
            lv_obj_set_flex_flow(eltern, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_flex_align(eltern, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        }
        werte_reihe(k, i, eltern, r, fn, fw, fn_px, neben, zb);
        i++;
    }
    werte_anzeigen(id);
}

/* ------------------------------------------------------------------ Rollo */

/*
 * Rollo-Kachel (docs/schnittstelle-kacheln-7.md 2.4). Aufbau einmal nach dem
 * Layout (Groesse bekannt), danach aendert wert/<id> nur den Zustandstext
 * (kachel_darstellen). Anordnung nach Kachelfeldern wie die Editor-Vorschau:
 *  - b == h: Text klein oben, Zustand gross, unten zwei Tasten nebeneinander
 *    (je halbe Breite, Hoehe 32 % der Kachel); Symbol erst ab 2 x 2
 *  - b > h:  links Symbol, Text, Zustand; rechts die Tasten uebereinander
 *  - h > b:  Text, Symbol, Zustand, darunter die Tasten uebereinander
 * Tippen auf eine Taste: Aufleuchten + aktion "hoch"/"runter"; der Rest der
 * Kachel nimmt keine Beruehrung an.
 */
#define ROLLO_LUECKE 8

static const int SYM_STUFEN[] = {72, 60, 44, 30, 22};

/* Symbolstufe: erste <= px, mindestens die kleinste */
static int sym_stufe_bis(int px)
{
    int anzahl = sizeof(SYM_STUFEN) / sizeof(SYM_STUFEN[0]);
    for (int i = 0; i < anzahl; i++) {
        if (SYM_STUFEN[i] <= px) {
            return SYM_STUFEN[i];
        }
    }
    return SYM_STUFEN[anzahl - 1];
}

static void rollo_event(lv_event_t *e)
{
    int code = (int)(intptr_t)lv_event_get_user_data(e);
    int id = code >> 1;
    kachel_t *k = &s_k[id];
    if (!k->obj || k->typ != KT_ROLLO || !k->steuerbar) {
        return;
    }
    const char *richtung = (code & 1) ? "runter" : "hoch";
    ESP_LOGI(TAG, "Rollo %d: %s", id, richtung);
    mqtt_aktion(id, richtung);
    aufleuchten(lv_event_get_current_target(e));
}

static void rollo_taste(kachel_t *k, int id, lv_obj_t *eltern, int32_t b, int32_t h, bool runter)
{
    lv_obj_t *t = lv_obj_create(eltern);
    lv_obj_remove_style_all(t);
    lv_obj_set_size(t, b, h);
    lv_obj_set_style_radius(t, 18, 0);
    lv_obj_set_style_bg_color(t, text_farbe_fuer(k->farbe), 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_20, 0);
    lv_obj_set_style_bg_color(t, lv_color_hex(k->farbe_an), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_text_color(t, text_farbe_fuer(k->farbe_an), LV_STATE_PRESSED);
    aufleuchten_stil(t, k->farbe_an);
    lv_obj_set_style_opa(t, LV_OPA_30, LV_STATE_DISABLED);
    lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS | LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_set_ext_click_area(t, 16);
    if (k->steuerbar) {
        lv_obj_add_event_cb(t, rollo_event, LV_EVENT_CLICKED, (void *)(intptr_t)((id << 1) | (runter ? 1 : 0)));
    } else {
        lv_obj_add_state(t, LV_STATE_DISABLED);   /* ausgegraut, nimmt nichts an */
    }
    char sym[5] = "";
    schrift_symbol_utf8(runter ? "chevron-down" : "chevron-up", sym);
    lv_obj_t *l = lv_label_create(t);
    lv_obj_set_style_text_font(l, schrift_symbol(sym_stufe_bis((b < h ? b : h) * 55 / 100)), 0);
    lv_label_set_text(l, sym);
    lv_obj_center(l);
}

/*
 * Text, Symbol und Zustand in "box" (Hoehe h): Zustand so gross wie die
 * Seitenstufe erlaubt und passt, Symbol nur, wenn danach noch Platz ist.
 */
static void rollo_info(kachel_t *k, lv_obj_t *box, int32_t h, bool klein, bool symbol_zuerst, bool mit_symbol)
{
    int32_t luft = lv_obj_get_style_pad_row(box, 0);
    const lv_font_t *ft = schrift_text(stufe_bis(k->text_max * (klein ? 60 : 75) / 100));
    int32_t h_text = k->text[0] ? lv_font_get_line_height(ft) + luft : 0;

    int nt = sizeof(TEXT_STUFEN) / sizeof(TEXT_STUFEN[0]);
    const lv_font_t *fw = schrift_text(TEXT_STUFEN[nt - 1]);
    int32_t zw_max = lv_font_get_line_height(k->f_wert);
    for (int i = 0; i < nt; i++) {
        const lv_font_t *f = schrift_text(TEXT_STUFEN[i]);
        if (lv_font_get_line_height(f) > zw_max) {
            continue;
        }
        fw = f;
        if (h_text + lv_font_get_line_height(f) <= h) {
            break;
        }
    }
    const lv_font_t *fi = NULL;
    if (mit_symbol && k->sym[0]) {
        int ns = sizeof(SYM_STUFEN) / sizeof(SYM_STUFEN[0]);
        int32_t zi_max = lv_font_get_line_height(k->f_icon);
        for (int i = 0; i < ns && !fi; i++) {
            const lv_font_t *f = schrift_symbol(SYM_STUFEN[i]);
            int32_t zi = lv_font_get_line_height(f);
            if (zi <= zi_max && h_text + lv_font_get_line_height(fw) + luft + zi <= h) {
                fi = f;
            }
        }
    }

    for (int teil = 0; teil < 3; teil++) {
        /* Reihenfolge: Text, Symbol, Zustand bzw. Symbol, Text, Zustand */
        bool ist_text = symbol_zuerst ? teil == 1 : teil == 0;
        bool ist_symbol = symbol_zuerst ? teil == 0 : teil == 1;
        if (ist_text && k->text[0]) {
            char t[96];
            text_anpassen(t, sizeof(t), k->text);
            lv_obj_t *l = label_einzeilig(box, ft, t, 1);
            lv_obj_set_width(l, lv_pct(100));
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
            if (klein) {
                lv_obj_set_style_text_opa(l, LV_OPA_80, 0);
            }
        } else if (ist_symbol && fi) {
            k->icon_lbl = lv_label_create(box);
            lv_obj_set_style_text_font(k->icon_lbl, fi, 0);
            lv_label_set_text(k->icon_lbl, k->sym);
        } else if (teil == 2) {
            k->wert_lbl = label_einzeilig(box, fw, "–", 1);
            lv_obj_set_width(k->wert_lbl, lv_pct(100));
            lv_obj_set_style_text_align(k->wert_lbl, LV_TEXT_ALIGN_CENTER, 0);
        }
    }
}

static void rollo_aufbauen(kachel_t *k, int id)
{
    lv_obj_t *o = k->obj;
    int32_t b = lv_obj_get_content_width(o);
    int32_t h = lv_obj_get_content_height(o);
    bool breit = k->b > k->h, hoch = k->h > k->b;
    lv_obj_set_flex_flow(o, breit ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(o, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(o, ROLLO_LUECKE, 0);
    lv_obj_set_style_pad_column(o, ROLLO_LUECKE, 0);

    lv_obj_t *info = behaelter(o);
    lv_obj_set_flex_flow(info, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(info, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(info, 4, 0);
    lv_obj_t *tasten = behaelter(o);
    lv_obj_set_style_pad_row(tasten, ROLLO_LUECKE, 0);
    lv_obj_set_style_pad_column(tasten, ROLLO_LUECKE, 0);

    int32_t tb, th;   /* Groesse einer Taste */
    if (breit) {
        int32_t rb = b * 2 / 5;
        lv_obj_set_size(info, b - rb - ROLLO_LUECKE, h);
        lv_obj_set_size(tasten, rb, h);
        lv_obj_set_flex_flow(tasten, LV_FLEX_FLOW_COLUMN);
        tb = rb;
        th = (h - ROLLO_LUECKE) / 2;
        rollo_info(k, info, h, false, true, true);
    } else if (hoch) {
        int32_t tasten_h = h * 45 / 100;
        lv_obj_set_size(info, b, h - tasten_h - ROLLO_LUECKE);
        lv_obj_set_size(tasten, b, tasten_h);
        lv_obj_set_flex_flow(tasten, LV_FLEX_FLOW_COLUMN);
        tb = b;
        th = (tasten_h - ROLLO_LUECKE) / 2;
        rollo_info(k, info, h - tasten_h - ROLLO_LUECKE, false, false, true);
    } else {
        th = lv_obj_get_height(o) * 32 / 100;
        lv_obj_set_size(info, b, h - th - ROLLO_LUECKE);
        lv_obj_set_size(tasten, b, th);
        lv_obj_set_flex_flow(tasten, LV_FLEX_FLOW_ROW);
        tb = (b - ROLLO_LUECKE) / 2;
        rollo_info(k, info, h - th - ROLLO_LUECKE, true, false, k->b >= 2);
    }
    rollo_taste(k, id, tasten, tb, th, false);
    rollo_taste(k, id, tasten, tb, th, true);
    kachel_darstellen(id);
}

/* ------------------------------------------------------------------ Aufbau Kachel */

static void kachel_erstellen(lv_obj_t *raster, const cJSON *kj, schriften_t f)
{
    int id = zahl(kj, "id", -1);
    if (id < 0 || id >= MAX_ID) {
        return;
    }
    kachel_t *k = &s_k[id];
    if (k->obj) {
        ESP_LOGW(TAG, "Kachel-ID %d doppelt, zweite Kachel ignoriert", id);
        return;
    }
    memset(k, 0, sizeof(*k));

    const char *typ = text(kj, "typ");
    k->typ = strcmp(typ, "schalter") == 0 ? KT_SCHALTER
           : strcmp(typ, "taster") == 0   ? KT_TASTER
           : strcmp(typ, "dimmer") == 0   ? KT_DIMMER
           : strcmp(typ, "frei") == 0     ? KT_FREI
           : strcmp(typ, "kalender") == 0 ? KT_KALENDER
           : strcmp(typ, "energie") == 0  ? KT_ENERGIE
           : (strcmp(typ, "balken") == 0 || strcmp(typ, "linie") == 0) ? KT_DIAGRAMM
           : strcmp(typ, "kamera") == 0   ? KT_KAMERA
           : strcmp(typ, "spotify") == 0  ? KT_SPOTIFY
           : strcmp(typ, "spotify_fav") == 0 ? KT_SPOTIFY_FAV
           : strcmp(typ, "werte") == 0    ? KT_WERTE
           : strcmp(typ, "wetter") == 0   ? KT_WETTER
           : strcmp(typ, "rollo") == 0    ? KT_ROLLO
           : strcmp(typ, "heizung") == 0  ? KT_HEIZUNG
           : strcmp(typ, "seite") == 0    ? KT_SEITE
           : KT_ANZEIGE;   /* "anzeige" und unbekannte Typen: nur anzeigen */
    k->tap      = cJSON_IsTrue(cJSON_GetObjectItem(kj, "tap"));
    if (k->typ == KT_ENERGIE) {
        k->tap = cJSON_IsTrue(cJSON_GetObjectItem(cJSON_GetObjectItem(kj, "energie"), "umschalten"));
    } else if (k->typ == KT_DIAGRAMM || k->typ == KT_KAMERA || k->typ == KT_SPOTIFY || k->typ == KT_WERTE
               || k->typ == KT_WETTER || k->typ == KT_ROLLO || k->typ == KT_HEIZUNG || k->typ == KT_SEITE) {
        /* Diagramm/Werte/Wetter: kein Tippen; Kamera/Spotify/Heizung: Vollbild im eigenen
         * Modul; Rollo: nur die Tasten; Seite: eigener Fall in kachel_event */
        k->tap = false;
    }
    k->cfg      = kj;
    int b = zahl(kj, "b", 1), h = zahl(kj, "h", 1);
    k->b        = (uint8_t)(b < 1 ? 1 : b > 8 ? 8 : b);
    k->h        = (uint8_t)(h < 1 ? 1 : h > 8 ? 8 : h);
    k->farbe    = farbe_lesen(kj, "farbe", FARBE_KACHEL);
    k->farbe_an = farbe_lesen(kj, "farbe_an", FARBE_AKTIV);
    k->min      = kommazahl(kj, "min", 0);
    k->max      = kommazahl(kj, "max", 100);
    if (k->max <= k->min) {
        k->max = k->min + 100;
    }
    strlcpy(k->text, text(kj, "text"), sizeof(k->text));
    k->ziel = -1;
    if (k->typ == KT_ROLLO) {
        /* fehlt "steuerbar", gilt die Kachel als bedienbar */
        k->steuerbar = !cJSON_IsFalse(cJSON_GetObjectItem(cJSON_GetObjectItem(kj, "rollo"), "steuerbar"));
    } else if (k->typ == KT_SEITE) {
        int ziel = zahl(cJSON_GetObjectItem(kj, "seite"), "ziel", -1);
        k->ziel = (int8_t)(ziel >= 0 && ziel < MAX_SEITEN ? ziel : -1);
        /* ohne Kacheltext: Name der Zielseite (docs/schnittstelle-kacheln-7.md 4.1) */
        if (!k->text[0] && k->ziel >= 0) {
            strlcpy(k->text, text(cJSON_GetArrayItem(s_aufbau_seiten, k->ziel), "name"), sizeof(k->text));
        }
    }

    /* Knopf nur, wenn Tippen etwas ausloest */
    bool knopf = k->typ == KT_SCHALTER || k->typ == KT_TASTER || k->typ == KT_DIMMER
              || k->typ == KT_SPOTIFY_FAV || k->typ == KT_SEITE
              || ((k->typ == KT_FREI || k->typ == KT_ENERGIE) && k->tap);
    lv_obj_t *o = knopf ? lv_button_create(raster) : lv_obj_create(raster);
    k->obj = o;
    lv_obj_set_grid_cell(o, LV_GRID_ALIGN_STRETCH, zahl(kj, "x", 0), k->b,
                            LV_GRID_ALIGN_STRETCH, zahl(kj, "y", 0), k->h);
    lv_obj_set_style_radius(o, 28, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_shadow_width(o, 0, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(o, 8, 0);
    lv_obj_set_style_pad_row(o, 4, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    k->text_max = f.text_max;

    if (INHALT_MODUL(k->typ)) {
        /* Inhalt erzeugt ui_energie.c / ui_diagramm.c / ui_kamera.c, sobald die
         * Kachel ihre Groesse kennt (nach dem Aufbau aller Seiten, siehe
         * ui_konfig_uebernehmen) */
        if (k->typ == KT_KAMERA) {
            lv_obj_set_style_pad_all(o, 0, 0);   /* Bild bis zum Rand */
            lv_obj_set_style_clip_corner(o, true, 0);
        }
        if (k->tap) {
            lv_obj_add_event_cb(o, kachel_event, LV_EVENT_CLICKED, (void *)(intptr_t)id);
        }
        kachel_darstellen(id);
        return;
    }
    if (k->typ == KT_KALENDER) {
        kalender_erstellen(k, f);
        kachel_darstellen(id);
        return;
    }
    if (k->typ == KT_ROLLO) {
        /* Inhalt in rollo_aufbauen(), sobald die Groesse bekannt ist */
        k->f_icon = f.icon;
        k->f_wert = f.wert;
        if (!schrift_symbol_utf8(text(kj, "icon"), k->sym)
            && !schrift_symbol_utf8("bars-staggered", k->sym)) {
            schrift_symbol_utf8("window-maximize", k->sym);
        }
        kachel_darstellen(id);
        return;
    }
    if (k->typ == KT_WERTE) {
        /* Inhalt in werte_aufbauen(), sobald die Groesse bekannt ist */
        lv_obj_set_style_pad_hor(o, 16, 0);
        lv_obj_set_style_pad_ver(o, 12, 0);
        lv_obj_set_flex_flow(o, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(o, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        kachel_darstellen(id);
        return;
    }

    lv_obj_set_flex_flow(o, LV_FLEX_FLOW_COLUMN);
    /* von oben nach unten: Beschriftung, Zeile 2, Symbol, Zustand */
    lv_obj_set_flex_align(o, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    if (k->typ == KT_DIMMER) {
        lv_obj_add_event_cb(o, dimmer_event, LV_EVENT_SHORT_CLICKED, (void *)(intptr_t)id);
    } else if (knopf) {
        lv_obj_add_event_cb(o, kachel_event, LV_EVENT_CLICKED, (void *)(intptr_t)id);
    }
    /* Groesse bekannt -> Beschriftung einpassen, Trend zeichnen */
    lv_obj_add_event_cb(o, kachel_groesse_event, LV_EVENT_SIZE_CHANGED, (void *)(intptr_t)id);

    /* Trend als erstes Kind, damit er hinter Text und Wert liegt */
    if (zahl(kj, "trend", 0) > 0) {
        k->trend = calloc(1, sizeof(trend_t));
        if (k->trend) {
            k->trend_linie = lv_line_create(o);
            lv_obj_add_flag(k->trend_linie, LV_OBJ_FLAG_IGNORE_LAYOUT);
            lv_obj_remove_flag(k->trend_linie, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_style_line_width(k->trend_linie, 3, 0);
            lv_obj_set_style_line_rounded(k->trend_linie, true, 0);
            lv_obj_set_style_line_opa(k->trend_linie, LV_OPA_60, 0);
            sichtbar(k->trend_linie, false);   /* bis das erste Paket kommt */
        }
    }

    if (k->text[0]) {
        char t[96];
        text_anpassen(t, sizeof(t), k->text);
        k->text_lbl = lv_label_create(o);
        lv_label_set_text(k->text_lbl, t);
        lv_label_set_long_mode(k->text_lbl, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(k->text_lbl, lv_pct(100));
        lv_obj_set_style_text_align(k->text_lbl, LV_TEXT_ALIGN_CENTER, 0);
        /* endgueltige Groesse, sobald die Kachel ihre Masse kennt (kachel_groesse_event) */
        lv_obj_set_style_text_font(k->text_lbl, schrift_text(f.text_max), 0);
    }
    z2_erstellen(k, kj, f);
    if (!schrift_symbol_utf8(text(kj, "icon"), k->sym)) {
        k->sym[0] = 0;
        if (k->typ == KT_SPOTIFY_FAV) {
            schrift_symbol_utf8("music", k->sym);   /* Standardsymbol laut Vertrag */
        } else if (k->typ == KT_SEITE) {
            schrift_symbol_utf8("arrow-right", k->sym);
        }
    }
    if (!schrift_symbol_utf8(text(kj, "icon_an"), k->sym_an)) {
        k->sym_an[0] = 0;
    }
    /* Symbol-Label immer anlegen: eine Zustandsregel kann spaeter ein Symbol
     * setzen; ohne Symbol bleibt es versteckt (zaehlt dann nicht im Layout) */
    k->icon_lbl = lv_label_create(o);
    lv_label_set_text(k->icon_lbl, k->sym[0] ? k->sym : k->sym_an);
    lv_obj_set_style_text_font(k->icon_lbl, f.icon, 0);
    sichtbar(k->icon_lbl, k->sym[0] || k->sym_an[0]);
    if (k->typ != KT_TASTER && k->typ != KT_SPOTIFY_FAV && k->typ != KT_SEITE) {
        k->wert_lbl = lv_label_create(o);
        lv_obj_set_style_text_font(k->wert_lbl, f.wert, 0);
    }
    if (k->typ == KT_SEITE) {
        aufleuchten_stil(o, k->farbe_an);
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

/*
 * Ohne Kopfzeile: 3 s Halten in den oberen 40 px oeffnet die Einrichtung.
 * Ausgewertet ueber die Ereignisse des Eingabegeraets, damit die Kacheln der
 * ersten Reihe (ab y = 20) normal bedienbar bleiben.
 */
#define HALTEN_RAND_PX 40
#define HALTEN_MS      3000

static void halten_timer_cb(lv_timer_t *t)
{
    (void)t;
    s_halten_timer = NULL;   /* einmaliger Timer, loescht sich selbst */
    lv_indev_t *in = s_halten_indev;
    if (!in || lv_indev_get_state(in) != LV_INDEV_STATE_PRESSED || s_kopf_cfg.zeigen) {
        return;
    }
    lv_point_t p;
    lv_indev_get_point(in, &p);
    if (p.y >= HALTEN_RAND_PX) {
        return;
    }
    lv_indev_wait_release(in);
    einrichtung_oeffnen(true);
}

static void halten_indev_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_RELEASED) {
        return;
    }
    if (s_halten_timer) {
        lv_timer_delete(s_halten_timer);
        s_halten_timer = NULL;
    }
    if (code != LV_EVENT_PRESSED || s_kopf_cfg.zeigen || !s_konfiguriert || s_neustart
        || lv_screen_active() != s_haupt || s_dialog
        || (s_sperre && !lv_obj_has_flag(s_sperre, LV_OBJ_FLAG_HIDDEN))) {
        return;
    }
    lv_point_t p;
    lv_indev_get_point(s_halten_indev, &p);
    if (p.y < HALTEN_RAND_PX) {
        s_halten_timer = lv_timer_create(halten_timer_cb, HALTEN_MS, NULL);
        lv_timer_set_repeat_count(s_halten_timer, 1);
        lv_timer_set_auto_delete(s_halten_timer, true);
    }
}

/* einmal am ersten Zeiger-Eingabegeraet anmelden */
static void halten_anmelden(void)
{
    if (s_halten_indev) {
        return;
    }
    lv_indev_t *in = NULL;
    while ((in = lv_indev_get_next(in)) != NULL) {
        if (lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER) {
            break;
        }
    }
    if (!in) {
        ESP_LOGW(TAG, "kein Touch-Eingabegeraet: Halten oben nicht moeglich");
        return;
    }
    s_halten_indev = in;
    lv_indev_add_event_cb(in, halten_indev_event, LV_EVENT_ALL, NULL);
}

/* Label mit Text zeigen, ohne Schalter oder ohne Text verstecken */
static void kopf_label_zeigen(lv_obj_t *l, bool an, const char *t)
{
    if (!l) {
        return;
    }
    if (an && t[0]) {
        if (strcmp(lv_label_get_text(l), t) != 0) {
            lv_label_set_text(l, t);
        }
        sichtbar(l, true);
    } else {
        sichtbar(l, false);
    }
}

static void kopf_temp_zeigen(const kopf_t *k)
{
    char t[64] = "";
    if (s_temp[0]) {
        char sym[5] = "";
        schrift_symbol_utf8("temperature-half", sym);
        snprintf(t, sizeof(t), "%s %s", sym, s_temp);
    }
    kopf_label_zeigen(k->temp, s_kopf_cfg.temp, t);
}

static void kopf_text_zeigen(const kopf_t *k)
{
    kopf_label_zeigen(k->text, s_kopf_cfg.text, s_kopf_text);
}

static void kopf_zeit_zeigen(const kopf_t *k)
{
    kopf_label_zeigen(k->zeit, s_kopf_cfg.uhr || s_kopf_cfg.sek, s_zeit);
    kopf_label_zeigen(k->datum, s_kopf_cfg.datum || s_kopf_cfg.wtag, s_datum);
}

static void kopf_netz_zeigen(const kopf_t *k)
{
    /* weiss = verbunden, orange = WLAN ok aber Symcon fehlt, rot = kein WLAN */
    uint32_t f = s_netz == 2 ? FARBE_TEXT_HELL : s_netz == 1 ? FARBE_WARNUNG : FARBE_FEHLER;
    lv_obj_set_style_text_color(k->wlan, lv_color_hex(f), 0);
    sichtbar(k->wlan, s_kopf_cfg.wlan);
}

/* Uhrzeit/Datum nach den Schaltern; nur bei Aenderung neu zeichnen */
static void kopf_uhr_aktualisieren(void)
{
    char z[sizeof(s_zeit)] = "", d[sizeof(s_datum)] = "";
    if (zeit_gueltig()) {
        time_t jetzt = time(NULL);
        struct tm t;
        localtime_r(&jetzt, &t);
        strftime(z, sizeof(z), s_kopf_cfg.sek ? "%H:%M:%S" : "%H:%M", &t);
        if (s_kopf_cfg.wtag && s_kopf_cfg.datum) {
            snprintf(d, sizeof(d), "%s %02d.%02d.", WOCHENTAG[t.tm_wday % 7], t.tm_mday, t.tm_mon + 1);
        } else if (s_kopf_cfg.wtag) {
            strlcpy(d, WOCHENTAG[t.tm_wday % 7], sizeof(d));
        } else if (s_kopf_cfg.datum) {
            snprintf(d, sizeof(d), "%02d.%02d.", t.tm_mday, t.tm_mon + 1);
        }
    }
    if (strcmp(z, s_zeit) != 0 || strcmp(d, s_datum) != 0) {
        strlcpy(s_zeit, z, sizeof(s_zeit));
        strlcpy(s_datum, d, sizeof(s_datum));
        for (int i = 0; i < s_kopf_anzahl; i++) {
            kopf_zeit_zeigen(&s_kopf[i]);
        }
    }
}

static void sek_timer_cb(lv_timer_t *t)
{
    (void)t;
    kopf_uhr_aktualisieren();
}

static bool schalter(const cJSON *o, const char *name, bool standard)
{
    const cJSON *z = cJSON_GetObjectItem(o, name);
    if (cJSON_IsBool(z)) {
        return cJSON_IsTrue(z);
    }
    return cJSON_IsNumber(z) ? z->valuedouble != 0 : standard;
}

/* config "kopf" (4.2); fehlt es, gilt die bisherige Kopfzeile */
static void kopf_cfg_lesen(const cJSON *root)
{
    const cJSON *kj = cJSON_GetObjectItem(root, "kopf");
    kopf_cfg_t c = KOPF_STANDARD;
    if (cJSON_IsObject(kj)) {
        c.zeigen = schalter(kj, "zeigen", c.zeigen);
        c.titel  = schalter(kj, "titel", c.titel);
        c.temp   = schalter(kj, "temp", c.temp);
        c.uhr    = schalter(kj, "uhr", c.uhr);
        c.sek    = schalter(kj, "sek", c.sek);
        c.datum  = schalter(kj, "datum", c.datum);
        c.wtag   = schalter(kj, "wtag", c.wtag);
        c.wlan   = schalter(kj, "wlan", c.wlan);
        c.text   = schalter(kj, "text", c.text);
    }
    s_kopf_cfg = c;

    /* Sekunden-Timer nur, wenn die Uhr mit Sekunden gezeigt wird */
    bool sek = c.zeigen && c.sek;
    if (sek && !s_sek_timer) {
        s_sek_timer = lv_timer_create(sek_timer_cb, 250, NULL);
    } else if (!sek && s_sek_timer) {
        lv_timer_delete(s_sek_timer);
        s_sek_timer = NULL;
    }
    kopf_uhr_aktualisieren();   /* Format evtl. geaendert */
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
    /* Reihenfolge: Temperatur, Text, Datum, Uhrzeit, WLAN; versteckte zaehlen nicht */
    lv_obj_t **labels[] = {&k->temp, &k->text, &k->datum, &k->zeit, &k->wlan};
    for (size_t i = 0; i < sizeof(labels) / sizeof(labels[0]); i++) {
        lv_obj_t *l = lv_label_create(z);
        lv_label_set_text(l, "");
        lv_obj_set_style_text_font(l, f, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(FARBE_TEXT_HELL), 0);
        *labels[i] = l;
    }
    /* freier Text: hoechstens ein Drittel der Breite, sonst "..." */
    lv_label_set_long_mode(k->text, LV_LABEL_LONG_DOT);
    lv_obj_set_style_max_width(k->text, lv_display_get_horizontal_resolution(NULL) / 3, 0);
    lv_label_set_text(k->wlan, LV_SYMBOL_WIFI);
    kopf_temp_zeigen(k);
    kopf_text_zeigen(k);
    kopf_zeit_zeigen(k);
    kopf_netz_zeigen(k);
    return z;
}

/* Waehrend des Wischens zwischen Seiten Animationen anhalten (fluessigeres Wischen) */
static void seiten_wischen(lv_event_t *ev)
{
    if (lv_event_get_target(ev) != lv_event_get_current_target(ev)) {
        return;   /* Scroll-Ereignis einer Unterseite */
    }
    ui_energie_pause(lv_event_get_code(ev) == LV_EVENT_SCROLL_BEGIN);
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
    for (int i = 0; s_wert && i < MAX_ID; i++) {
        s_wert[i].f = -1;   /* keine Farbe aus Zustandsregel */
    }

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
    if (s_halten_timer) {
        lv_timer_delete(s_halten_timer);
        s_halten_timer = NULL;
    }
    /* Energie-, Diagramm- und Kamera-Kacheln zuerst freigeben, solange ihre
     * Objekte noch bestehen */
    for (int i = 0; i < MAX_ID; i++) {
        kachel_t *k = &s_k[i];
        if (!k->griff) {
            continue;
        }
        switch (k->typ) {
        case KT_ENERGIE:  ui_energie_freigeben(k->griff);  break;
        case KT_DIAGRAMM: ui_diagramm_freigeben(k->griff); break;
        case KT_KAMERA:   ui_kamera_freigeben(k->griff);   break;
        case KT_SPOTIFY:  ui_spotify_freigeben(k->griff);  break;
        case KT_WETTER:   ui_wetter_freigeben(k->griff);   break;
        case KT_HEIZUNG:  ui_heizung_freigeben(k->griff);  break;
        default:          break;
        }
        k->griff = NULL;
    }
    /* Kopfzeile fuer alle Seiten (vor dem Aufbau: Rasterhoehe haengt davon ab) */
    kopf_cfg_lesen(root);
    halten_anmelden();
    lv_obj_t *scr = s_haupt;   /* nicht lv_screen_active(): evtl. ist die Einrichtung offen */
    lv_obj_clean(scr);
    s_warte_lbl = NULL;
    s_warte_status = NULL;
    s_kopf_anzahl = 0;
    s_tv = NULL;
    s_seiten_n = 0;
    /* Trend-Punkte erst nach dem Loeschen der Linien freigeben */
    for (int i = 0; i < MAX_ID; i++) {
        if (s_k[i].obj || s_k[i].trend) {
            free(s_k[i].trend);
            memset(&s_k[i], 0, sizeof(s_k[i]));
        }
    }
    for (int i = 0; i < MAX_SEITEN * 2; i++) {
        free(s_dsc[i]);
        s_dsc[i] = NULL;
    }

    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_t *tv = lv_tileview_create(scr);
    s_tv = tv;
    lv_obj_set_size(tv, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(tv, lv_color_hex(FARBE_HINTERGRUND), 0);
    lv_obj_set_scrollbar_mode(tv, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_event_cb(tv, seiten_wischen, LV_EVENT_SCROLL_BEGIN, NULL);
    lv_obj_add_event_cb(tv, seiten_wischen, LV_EVENT_SCROLL_END, NULL);

    const cJSON *seiten = cJSON_GetObjectItem(root, "seiten");
    const cJSON *kacheln = cJSON_GetObjectItem(root, "kacheln");
    int anzahl = cJSON_GetArraySize(seiten);
    if (anzahl > MAX_SEITEN) {
        anzahl = MAX_SEITEN;
    }
    s_seiten_n = anzahl;
    s_aufbau_seiten = seiten;   /* Seitennamen fuer "seite" ohne Text */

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

        /* Kopfzeile: Seitenname links, Status rechts; ohne Kopfzeile beginnt
         * das Raster am Seitenrand (y = 20) */
        if (s_kopf_cfg.zeigen) {
            lv_obj_t *kopf = lv_obj_create(seite);
            lv_obj_remove_style_all(kopf);
            lv_obj_set_size(kopf, lv_pct(100), LV_SIZE_CONTENT);
            lv_obj_set_flex_flow(kopf, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(kopf, s_kopf_cfg.titel ? LV_FLEX_ALIGN_SPACE_BETWEEN : LV_FLEX_ALIGN_END,
                                  LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_add_flag(kopf, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_style_pad_ver(kopf, 10, 0);
            lv_obj_add_event_cb(kopf, kopf_event, LV_EVENT_PRESSED, NULL);
            lv_obj_add_event_cb(kopf, kopf_event, LV_EVENT_PRESSING, NULL);
            if (s_kopf_cfg.titel) {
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
            }
            kopf_info(kopf);
        }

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

    s_aufbau_seiten = NULL;

    if (anzahl == 0) {
        lv_obj_t *l = lv_label_create(tv);
        lv_label_set_text(l, "Keine Seiten konfiguriert");
        lv_obj_set_style_text_color(l, lv_color_hex(FARBE_TEXT_HELL), 0);
        lv_obj_center(l);
    }

    /* Energie-, Diagramm-, Kamera-, Spotify-, Wetter-, Heizungs-, Rollo- und Werte-Kacheln: erst jetzt (einmal Layout
     * berechnen), damit die Container beim Erzeugen ihre endgueltige Groesse haben */
    bool modul_da = false;
    for (int i = 0; i < MAX_ID; i++) {
        modul_da |= s_k[i].obj && (INHALT_MODUL(s_k[i].typ) || s_k[i].typ == KT_WERTE || s_k[i].typ == KT_ROLLO);
    }
    if (modul_da) {
        lv_obj_update_layout(scr);
    }
    for (int i = 0; i < MAX_ID; i++) {
        kachel_t *k = &s_k[i];
        if (k->obj && k->cfg) {
            switch (k->typ) {
            case KT_ENERGIE:  k->griff = ui_energie_erzeugen(k->obj, "energie", k->cfg); break;
            case KT_DIAGRAMM: k->griff = ui_diagramm_erzeugen(k->obj, k->cfg);          break;
            case KT_KAMERA:   k->griff = ui_kamera_erzeugen(k->obj, k->cfg);            break;
            case KT_SPOTIFY:  k->griff = ui_spotify_erzeugen(k->obj, k->cfg);           break;
            case KT_WERTE:    werte_aufbauen(k, i);                                     break;
            case KT_ROLLO:    rollo_aufbauen(k, i);                                     break;
            case KT_HEIZUNG:
                k->griff = ui_heizung_erzeugen(k->obj, k->cfg, stufe_bis(k->text_max * 60 / 100));
                ui_heizung_paket(k->griff, s_heizung_paket[i]);   /* gemerktes Paket, NULL = keins */
                break;
            case KT_WETTER:
                k->griff = ui_wetter_erzeugen(k->obj, k->cfg);
                ui_wetter_paket(k->griff, s_wetter_paket[i]);   /* gemerktes Paket, NULL = keins */
                break;
            default:          break;
            }
        }
        k->cfg = NULL;   /* zeigt in root, das gleich geloescht wird */
    }

    s_konfiguriert = true;
    cJSON_Delete(root);
    ESP_LOGI(TAG, "%d Seite(n) aufgebaut", anzahl);
}

void ui_wert_setzen(int id, const char *t, bool an, float wert, int32_t farbe, const char *symbol)
{
    if (id < 0 || id >= MAX_ID || !s_wert) {
        return;
    }
    wert_t *w = &s_wert[id];
    strlcpy(w->t, t, sizeof(w->t));
    w->an = an;
    w->v = wert;
    w->gueltig = true;
    /* Zustandsregel gilt bis zum naechsten Wert-Paket */
    w->f = farbe;
    if (!symbol || !schrift_symbol_utf8(symbol, w->s)) {
        w->s[0] = 0;
    }
    kachel_darstellen(id);
}

void ui_trend_setzen(int id, const cJSON *paket)
{
    if (id < 0 || id >= MAX_ID || !s_k || !s_k[id].obj || !s_k[id].trend) {
        return;   /* Kachel ohne Trend (oder unbekannt) */
    }
    kachel_t *k = &s_k[id];
    const cJSON *p = cJSON_GetObjectItem(paket, "p");
    int n = 0;
    const cJSON *z;
    cJSON_ArrayForEach(z, p) {
        if (n >= TREND_N) {
            break;
        }
        int v = cJSON_IsNumber(z) ? z->valueint : 500;
        k->trend->p[n++] = (int16_t)(v < 0 ? 0 : v > 1000 ? 1000 : v);
    }
    k->trend->n = n;
    trend_zeichnen(k);
}

void ui_energie_setzen(int id, const cJSON *paket)
{
    if (id < 0 || id >= MAX_ID || !s_k || !s_k[id].obj || s_k[id].typ != KT_ENERGIE || !s_k[id].griff) {
        return;
    }
    ui_energie_paket(s_k[id].griff, paket);
}

void ui_diagramm_setzen(int id, const cJSON *paket)
{
    if (id < 0 || id >= MAX_ID || !s_k || !s_k[id].obj || s_k[id].typ != KT_DIAGRAMM || !s_k[id].griff) {
        return;
    }
    ui_diagramm_paket(s_k[id].griff, paket);
}

void ui_spotify_setzen(int id, const cJSON *paket)
{
    if (id < 0 || id >= MAX_ID || !s_k || !s_k[id].obj || s_k[id].typ != KT_SPOTIFY || !s_k[id].griff) {
        return;
    }
    ui_spotify_paket(s_k[id].griff, paket);
}

void ui_spotify_liste_setzen(int id, const cJSON *liste)
{
    if (id < 0 || id >= MAX_ID || !s_k || !s_k[id].obj || s_k[id].typ != KT_SPOTIFY || !s_k[id].griff) {
        return;
    }
    ui_spotify_liste(s_k[id].griff, liste);
}

void ui_kalender_setzen(int id, const cJSON *paket)
{
    if (id < 0 || id >= MAX_ID || !s_k || !s_k[id].obj || s_k[id].typ != KT_KALENDER || !s_k[id].kal_box) {
        return;
    }
    kalender_zeichnen(&s_k[id], paket);
}

void ui_werte_setzen(int id, const cJSON *paket)
{
    if (id < 0 || id >= MAX_ID) {
        return;
    }
    /* merken, auch ohne (passende) Kachel: das Paket kommt evtl. vor der
     * Konfiguration und wird nach einem Neuaufbau nicht erneut gesendet */
    if (!s_werte_txt[id]) {
        s_werte_txt[id] = heap_caps_calloc(1, sizeof(werte_txt_t), MALLOC_CAP_SPIRAM);
        if (!s_werte_txt[id]) {
            return;
        }
    }
    werte_txt_t *c = s_werte_txt[id];
    int n = 0;
    const cJSON *w;
    cJSON_ArrayForEach(w, cJSON_GetObjectItem(paket, "w")) {
        if (n >= WERTE_MAX) {
            break;
        }
        strlcpy(c->w[n], cJSON_IsString(w) ? w->valuestring : "", WERTE_TXT);
        n++;
    }
    c->n = (uint8_t)n;
    if (s_k && s_k[id].obj && s_k[id].typ == KT_WERTE) {
        werte_anzeigen(id);
    }
}

void ui_wetter_setzen(int id, const cJSON *paket)
{
    if (id < 0 || id >= MAX_ID) {
        return;
    }
    /* merken, auch ohne (passende) Kachel: kommt evtl. vor der Konfiguration
     * und wird nach einem Neuaufbau nicht erneut gesendet */
    cJSON *kopie = cJSON_Duplicate(paket, true);
    if (kopie) {
        cJSON_Delete(s_wetter_paket[id]);
        s_wetter_paket[id] = kopie;
    }
    if (s_k && s_k[id].obj && s_k[id].typ == KT_WETTER && s_k[id].griff) {
        ui_wetter_paket(s_k[id].griff, paket);
    }
}

void ui_heizung_setzen(int id, const cJSON *paket)
{
    if (id < 0 || id >= MAX_ID) {
        return;
    }
    /* merken, auch ohne (passende) Kachel: kommt evtl. vor der Konfiguration
     * und wird nach einem Neuaufbau evtl. nicht erneut gesendet */
    cJSON *kopie = cJSON_Duplicate(paket, true);
    if (kopie) {
        cJSON_Delete(s_heizung_paket[id]);
        s_heizung_paket[id] = kopie;
    }
    if (s_k && s_k[id].obj && s_k[id].typ == KT_HEIZUNG && s_k[id].griff) {
        ui_heizung_paket(s_k[id].griff, paket);
    }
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

    /* Uhrzeit/Datum, nur bei Aenderung neu zeichnen (mit Sekunden zusaetzlich
     * per s_sek_timer) */
    kopf_uhr_aktualisieren();
}

void ui_kopf_setzen(const char *temp, const char *t)
{
    if (strcmp(temp, s_temp) != 0) {
        strlcpy(s_temp, temp, sizeof(s_temp));
        for (int i = 0; i < s_kopf_anzahl; i++) {
            kopf_temp_zeigen(&s_kopf[i]);
        }
    }
    if (strcmp(t, s_kopf_text) != 0) {
        strlcpy(s_kopf_text, t, sizeof(s_kopf_text));
        for (int i = 0; i < s_kopf_anzahl; i++) {
            kopf_text_zeigen(&s_kopf[i]);
        }
    }
}

bool ui_wach(void)
{
    return s_sperre == NULL || lv_obj_has_flag(s_sperre, LV_OBJ_FLAG_HIDDEN);
}

void ui_sperre(bool aktiv)
{
    if (aktiv) {
        dialog_schliessen();
        ui_heizung_vollbild_schliessen();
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
