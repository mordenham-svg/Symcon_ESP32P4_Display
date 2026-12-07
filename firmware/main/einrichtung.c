/*
 * Einrichtungsseite: WLAN und MQTT-Server direkt am Display eintragen.
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "einrichtung.h"
#include "zugang.h"
#include "wlan.h"
#include "ui.h"
#include "schrift.h"
#include "lvgl.h"
#include "esp_system.h"
#include "esp_log.h"
#include "bsp/esp-bsp.h"
#include "anzeige_lock.h"

static const char *TAG = "einrichtung";

#define FARBE_HINTERGRUND 0x101418
#define FARBE_FELD        0x2a3038
#define FARBE_TASTE_SONDER 0x3a424c
#define FARBE_AKZENT      0xf2b33d
#define FARBE_TEXT        0xe8eaed
#define FARBE_LEISE       0x8a939e
#define FARBE_FEHLER      0xff6b6b

/* Tastaturhoehe: hochkant (1280 hoch) 460 px, 4B (720 hoch) 380 px,
 * quer (720/800 hoch, 1280 breit) 340 px - die Tasten sind dort breit genug;
 * oberhalb bleibt so noch das bearbeitete Feld sichtbar */
static int32_t tastatur_h(void)
{
    int32_t h = lv_display_get_vertical_resolution(NULL);
    if (h >= 1100) {
        return 460;
    }
    return lv_display_get_horizontal_resolution(NULL) > h ? 340 : 380;
}

/* Seitenrand: quer die Felder nicht ueber die volle Breite ziehen
 * (bei 1280 px ca. 1000 px breite Spalte), sonst 36 px */
static int32_t rand_seitlich(void)
{
    int32_t b = lv_display_get_horizontal_resolution(NULL);
    int32_t r = (b - 1000) / 2;
    return r > 36 ? r : 36;
}

enum { F_SSID, F_WPASS, F_SERVER, F_PORT, F_MUSER, F_MPASS, F_TOPIC, F_WEBPASS, F_ANZAHL };

static lv_obj_t *s_scr;
static lv_obj_t *s_form;
static lv_obj_t *s_kb;
static lv_obj_t *s_dd;
static lv_obj_t *s_such_lbl;
static lv_obj_t *s_meldung;
static lv_obj_t *s_feld[F_ANZAHL];

/* ---------------------------------------------------- Tastatur (QWERTZ) */

#define KB_TASTE(w) (LV_BUTTONMATRIX_CTRL_POPOVER | (w))

static const char *const kb_klein[] = {
    "1#", "q", "w", "e", "r", "t", "z", "u", "i", "o", "p", "ü", LV_SYMBOL_BACKSPACE, "\n",
    "ABC", "a", "s", "d", "f", "g", "h", "j", "k", "l", "ö", "ä", "\n",
    "_", "-", "y", "x", "c", "v", "b", "n", "m", ".", "/", "@", "ß", "\n",
    LV_SYMBOL_KEYBOARD, LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, ""
};
static const char *const kb_gross[] = {
    "1#", "Q", "W", "E", "R", "T", "Z", "U", "I", "O", "P", "Ü", LV_SYMBOL_BACKSPACE, "\n",
    "abc", "A", "S", "D", "F", "G", "H", "J", "K", "L", "Ö", "Ä", "\n",
    "_", "-", "Y", "X", "C", "V", "B", "N", "M", ".", "/", "@", "ß", "\n",
    LV_SYMBOL_KEYBOARD, LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, ""
};
static const lv_buttonmatrix_ctrl_t kb_ctrl[] = {
    LV_KEYBOARD_CTRL_BUTTON_FLAGS | 5,
    KB_TASTE(4), KB_TASTE(4), KB_TASTE(4), KB_TASTE(4), KB_TASTE(4), KB_TASTE(4),
    KB_TASTE(4), KB_TASTE(4), KB_TASTE(4), KB_TASTE(4), KB_TASTE(4),
    LV_BUTTONMATRIX_CTRL_CHECKED | 6,

    LV_KEYBOARD_CTRL_BUTTON_FLAGS | 6,
    KB_TASTE(4), KB_TASTE(4), KB_TASTE(4), KB_TASTE(4), KB_TASTE(4), KB_TASTE(4),
    KB_TASTE(4), KB_TASTE(4), KB_TASTE(4), KB_TASTE(4), KB_TASTE(4),

    KB_TASTE(1), KB_TASTE(1), KB_TASTE(1), KB_TASTE(1), KB_TASTE(1), KB_TASTE(1), KB_TASTE(1),
    KB_TASTE(1), KB_TASTE(1), KB_TASTE(1), KB_TASTE(1), KB_TASTE(1), KB_TASTE(1),

    LV_KEYBOARD_CTRL_BUTTON_FLAGS | 2, LV_BUTTONMATRIX_CTRL_CHECKED | 2, 6,
    LV_BUTTONMATRIX_CTRL_CHECKED | 2, LV_KEYBOARD_CTRL_BUTTON_FLAGS | 2,
};

static void tastatur_zeigen(lv_obj_t *ta)
{
    bool zahl = (ta == s_feld[F_PORT]);
    lv_keyboard_set_mode(s_kb, zahl ? LV_KEYBOARD_MODE_NUMBER : LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_keyboard_set_textarea(s_kb, ta);
    lv_obj_remove_flag(s_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_height(s_form, lv_obj_get_height(s_scr) - tastatur_h());
    lv_obj_update_layout(s_form);
    lv_obj_scroll_to_view(ta, LV_ANIM_ON);
}

static void tastatur_weg(void)
{
    lv_keyboard_set_textarea(s_kb, NULL);
    lv_obj_add_flag(s_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_height(s_form, lv_pct(100));
    for (int i = 0; i < F_ANZAHL; i++) {
        lv_obj_remove_state(s_feld[i], LV_STATE_FOCUSED);
    }
}

static void tastatur_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_CANCEL) {
        tastatur_weg();
        return;
    }
    if (code == LV_EVENT_READY) {
        /* OK springt ins naechste Feld */
        lv_obj_t *ta = lv_keyboard_get_textarea(s_kb);
        for (int i = 0; i < F_ANZAHL - 1; i++) {
            if (s_feld[i] == ta) {
                lv_obj_remove_state(ta, LV_STATE_FOCUSED);
                lv_obj_add_state(s_feld[i + 1], LV_STATE_FOCUSED);
                tastatur_zeigen(s_feld[i + 1]);
                return;
            }
        }
        tastatur_weg();
    }
}

static void feld_event(lv_event_t *e)
{
    lv_obj_t *ta = lv_event_get_target(e);
    for (int i = 0; i < F_ANZAHL; i++) {
        if (s_feld[i] != ta) {
            lv_obj_remove_state(s_feld[i], LV_STATE_FOCUSED);
        }
    }
    lv_obj_add_state(ta, LV_STATE_FOCUSED);
    tastatur_zeigen(ta);
}

/* ---------------------------------------------------- Bausteine */

static lv_obj_t *ueberschrift(const char *t)
{
    lv_obj_t *l = lv_label_create(s_form);
    lv_label_set_text(l, t);
    lv_obj_set_style_text_font(l, schrift_text(30), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(FARBE_AKZENT), 0);
    lv_obj_set_style_pad_top(l, 18, 0);
    return l;
}

static lv_obj_t *feld(int nr, const char *beschriftung, const char *wert, bool passwort, int max)
{
    lv_obj_t *l = lv_label_create(s_form);
    lv_label_set_text(l, beschriftung);
    lv_obj_set_style_text_font(l, schrift_text(22), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(FARBE_LEISE), 0);

    lv_obj_t *ta = lv_textarea_create(s_form);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_max_length(ta, max);
    lv_textarea_set_password_mode(ta, passwort);
    lv_textarea_set_text(ta, wert);
    lv_obj_set_width(ta, lv_pct(100));
    lv_obj_set_style_text_font(ta, schrift_text(30), 0);
    lv_obj_set_style_text_color(ta, lv_color_hex(FARBE_TEXT), 0);
    lv_obj_set_style_bg_color(ta, lv_color_hex(FARBE_FELD), 0);
    lv_obj_set_style_bg_opa(ta, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ta, 2, 0);
    lv_obj_set_style_border_color(ta, lv_color_hex(FARBE_FELD), 0);
    lv_obj_set_style_border_color(ta, lv_color_hex(FARBE_AKZENT), LV_STATE_FOCUSED);
    lv_obj_set_style_radius(ta, 14, 0);
    lv_obj_set_style_pad_all(ta, 16, 0);
    lv_obj_set_style_bg_color(ta, lv_color_hex(FARBE_AKZENT), LV_PART_CURSOR | LV_STATE_FOCUSED);
    lv_obj_add_event_cb(ta, feld_event, LV_EVENT_CLICKED, NULL);
    s_feld[nr] = ta;
    return ta;
}

static lv_obj_t *knopf(lv_obj_t *eltern, const char *t, uint32_t farbe, uint32_t textfarbe, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_button_create(eltern);
    lv_obj_set_height(b, 96);
    lv_obj_set_style_radius(b, 18, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(farbe), 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, t);
    lv_obj_set_style_text_font(l, schrift_text(30), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(textfarbe), 0);
    lv_obj_center(l);
    return b;
}

static void meldung(const char *t, bool fehler)
{
    lv_label_set_text(s_meldung, t);
    lv_obj_set_style_text_color(s_meldung, lv_color_hex(fehler ? FARBE_FEHLER : FARBE_AKZENT), 0);
    lv_obj_scroll_to_view(s_meldung, LV_ANIM_ON);
}

/* ---------------------------------------------------- WLAN-Suche */

static void suche_fertig(const char *liste, int anzahl)
{
    /* kommt aus der Such-Task */
    if (!anzeige_sperren(3000)) {
        return;
    }
    if (s_dd) {
        lv_dropdown_set_options(s_dd, anzahl ? liste : "");
        lv_dropdown_set_text(s_dd, anzahl ? "Netz auswählen …" : "keine Netze gefunden");
        lv_label_set_text(s_such_lbl, LV_SYMBOL_REFRESH);
    }
    anzeige_freigeben();
}

static void suchen_event(lv_event_t *e)
{
    (void)e;
    lv_label_set_text(s_such_lbl, "…");
    lv_dropdown_set_text(s_dd, "suche Netze …");
    wlan_suchen(suche_fertig);
}

static void netz_gewaehlt(lv_event_t *e)
{
    char ssid[34];
    lv_dropdown_get_selected_str(s_dd, ssid, sizeof(ssid));
    lv_textarea_set_text(s_feld[F_SSID], ssid);
    lv_dropdown_set_text(s_dd, "Netz auswählen …");
    /* gleich weiter zum Passwort */
    lv_textarea_set_text(s_feld[F_WPASS], "");
    lv_obj_add_state(s_feld[F_WPASS], LV_STATE_FOCUSED);
    tastatur_zeigen(s_feld[F_WPASS]);
}

/* ---------------------------------------------------- Speichern / Abbrechen */

static void schliessen(void)
{
    lv_obj_t *alt = s_scr;
    s_scr = s_form = s_kb = s_dd = s_such_lbl = s_meldung = NULL;
    memset(s_feld, 0, sizeof(s_feld));
    lv_screen_load(ui_hauptbildschirm());
    lv_obj_delete_async(alt);
}

static void abbrechen_event(lv_event_t *e)
{
    (void)e;
    schliessen();
}

static void neustart(lv_timer_t *t)
{
    (void)t;
    esp_restart();
}

static void speichern_event(lv_event_t *e)
{
    (void)e;
    zugang_t z = g_zugang;
    strlcpy(z.ssid, lv_textarea_get_text(s_feld[F_SSID]), sizeof(z.ssid));
    strlcpy(z.wlan_pass, lv_textarea_get_text(s_feld[F_WPASS]), sizeof(z.wlan_pass));
    strlcpy(z.server, lv_textarea_get_text(s_feld[F_SERVER]), sizeof(z.server));
    z.port = atoi(lv_textarea_get_text(s_feld[F_PORT]));
    strlcpy(z.mqtt_user, lv_textarea_get_text(s_feld[F_MUSER]), sizeof(z.mqtt_user));
    strlcpy(z.mqtt_pass, lv_textarea_get_text(s_feld[F_MPASS]), sizeof(z.mqtt_pass));
    strlcpy(z.topic, lv_textarea_get_text(s_feld[F_TOPIC]), sizeof(z.topic));
    strlcpy(z.web_pass, lv_textarea_get_text(s_feld[F_WEBPASS]), sizeof(z.web_pass));

    /* Topic ohne Schraegstrich am Ende */
    size_t tl = strlen(z.topic);
    while (tl && z.topic[tl - 1] == '/') {
        z.topic[--tl] = 0;
    }

    if (!z.ssid[0]) {
        meldung("Bitte WLAN-Namen eintragen.", true);
        return;
    }
    if (strlen(z.wlan_pass) > 0 && strlen(z.wlan_pass) < 8) {
        meldung("Das WLAN-Passwort hat mindestens 8 Zeichen.", true);
        return;
    }
    if (!z.server[0]) {
        meldung("Bitte den MQTT-Server eintragen.", true);
        return;
    }
    if (z.port < 1 || z.port > 65535) {
        meldung("Der Port muss zwischen 1 und 65535 liegen.", true);
        return;
    }
    if (!z.topic[0] || strchr(z.topic, '#') || strchr(z.topic, '+')) {
        meldung("Bitte ein Topic ohne # und + eintragen.", true);
        return;
    }
    if (!zugang_speichern(&z)) {
        meldung("Speichern fehlgeschlagen.", true);
        return;
    }
    tastatur_weg();
    meldung("Gespeichert – das Display startet neu …", false);
    ESP_LOGI(TAG, "Neustart mit neuen Zugangsdaten");
    lv_timer_t *t = lv_timer_create(neustart, 1200, NULL);
    lv_timer_set_repeat_count(t, 1);
}

static void zeigen_event(lv_event_t *e)
{
    bool an = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    lv_textarea_set_password_mode(s_feld[F_WPASS], !an);
    lv_textarea_set_password_mode(s_feld[F_MPASS], !an);
    lv_textarea_set_password_mode(s_feld[F_WEBPASS], !an);
}

/* ---------------------------------------------------- Aufbau */

void einrichtung_oeffnen(bool abbrechen_moeglich)
{
    if (s_scr) {
        return;   /* schon offen */
    }

    s_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_scr, lv_color_hex(FARBE_HINTERGRUND), 0);
    lv_obj_set_style_pad_all(s_scr, 0, 0);
    lv_obj_remove_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);

    s_form = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_form);
    lv_obj_set_size(s_form, lv_pct(100), lv_pct(100));
    lv_obj_set_style_pad_hor(s_form, rand_seitlich(), 0);
    lv_obj_set_style_pad_ver(s_form, 32, 0);
    lv_obj_set_style_pad_row(s_form, 10, 0);
    lv_obj_set_flex_flow(s_form, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(s_form, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_form, LV_SCROLLBAR_MODE_ACTIVE);

    lv_obj_t *titel = lv_label_create(s_form);
    lv_label_set_text(titel, "Einrichtung");
    lv_obj_set_style_text_font(titel, schrift_text(44), 0);
    lv_obj_set_style_text_color(titel, lv_color_hex(FARBE_TEXT), 0);

    lv_obj_t *info = lv_label_create(s_form);
    lv_label_set_text(info, "WLAN und MQTT-Server von IP-Symcon");
    lv_obj_set_style_text_font(info, schrift_text(22), 0);
    lv_obj_set_style_text_color(info, lv_color_hex(FARBE_LEISE), 0);

    /* --- WLAN */
    ueberschrift("WLAN");

    lv_obj_t *zeile = lv_obj_create(s_form);
    lv_obj_remove_style_all(zeile);
    lv_obj_set_size(zeile, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(zeile, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(zeile, 12, 0);

    s_dd = lv_dropdown_create(zeile);
    lv_obj_set_flex_grow(s_dd, 1);
    lv_dropdown_set_options(s_dd, "");
    lv_dropdown_set_text(s_dd, "suche Netze …");
    lv_obj_set_style_text_font(s_dd, schrift_text(28), 0);
    lv_obj_set_style_text_color(s_dd, lv_color_hex(FARBE_TEXT), 0);
    lv_obj_set_style_bg_color(s_dd, lv_color_hex(FARBE_FELD), 0);
    lv_obj_set_style_border_width(s_dd, 0, 0);
    lv_obj_set_style_radius(s_dd, 14, 0);
    lv_obj_set_style_pad_all(s_dd, 18, 0);
    lv_obj_t *liste = lv_dropdown_get_list(s_dd);
    lv_obj_set_style_text_font(liste, schrift_text(30), 0);
    lv_obj_set_style_max_height(liste, lv_display_get_vertical_resolution(NULL) / 2, 0);   /* 5": 640 */
    lv_obj_set_style_pad_row(liste, 14, 0);
    lv_obj_add_event_cb(s_dd, netz_gewaehlt, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *such = knopf(zeile, LV_SYMBOL_REFRESH, FARBE_FELD, FARBE_TEXT, suchen_event);
    lv_obj_set_width(such, 110);
    s_such_lbl = lv_obj_get_child(such, 0);

    feld(F_SSID, "WLAN-Name (SSID)", g_zugang.ssid, false, 32);
    feld(F_WPASS, "WLAN-Passwort", g_zugang.wlan_pass, true, 64);

    /* --- MQTT */
    ueberschrift("MQTT-Server (IP-Symcon)");
    feld(F_SERVER, "Server (IP-Adresse oder Name)", g_zugang.server, false, 63);
    char port[8];
    snprintf(port, sizeof(port), "%d", g_zugang.port);
    feld(F_PORT, "Port", port, false, 5);
    lv_textarea_set_accepted_chars(s_feld[F_PORT], "0123456789");
    feld(F_MUSER, "Benutzer (leer = ohne Anmeldung)", g_zugang.mqtt_user, false, 63);
    feld(F_MPASS, "Passwort", g_zugang.mqtt_pass, true, 63);
    feld(F_TOPIC, "Topic dieses Displays (wie im Symcon-Modul)", g_zugang.topic, false, 63);

    /* --- Update-Webseite */
    ueberschrift("Firmware-Update im Browser");
    feld(F_WEBPASS, "Passwort der Webseite, Benutzer admin (leer = ohne)", g_zugang.web_pass, true, 32);

    lv_obj_t *cb = lv_checkbox_create(s_form);
    lv_checkbox_set_text(cb, "Passwörter anzeigen");
    lv_obj_set_style_text_font(cb, schrift_text(24), 0);
    lv_obj_set_style_text_color(cb, lv_color_hex(FARBE_TEXT), 0);
    lv_obj_set_style_pad_top(cb, 14, 0);
    lv_obj_add_event_cb(cb, zeigen_event, LV_EVENT_VALUE_CHANGED, NULL);

    s_meldung = lv_label_create(s_form);
    lv_label_set_text(s_meldung, "");
    lv_label_set_long_mode(s_meldung, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_meldung, lv_pct(100));
    lv_obj_set_style_text_font(s_meldung, schrift_text(26), 0);

    lv_obj_t *knoepfe = lv_obj_create(s_form);
    lv_obj_remove_style_all(knoepfe);
    lv_obj_set_size(knoepfe, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(knoepfe, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(knoepfe, 16, 0);
    lv_obj_set_style_pad_top(knoepfe, 12, 0);
    if (abbrechen_moeglich) {
        lv_obj_t *ab = knopf(knoepfe, "Abbrechen", FARBE_FELD, FARBE_TEXT, abbrechen_event);
        lv_obj_set_flex_grow(ab, 1);
    }
    lv_obj_t *sp = knopf(knoepfe, "Speichern", FARBE_AKZENT, 0x1a1a1a, speichern_event);
    lv_obj_set_flex_grow(sp, 1);

    lv_obj_t *hinweis = lv_label_create(s_form);
    lv_label_set_text(hinweis, "Später wieder öffnen: Kopfzeile 3 Sekunden gedrückt halten.");
    lv_label_set_long_mode(hinweis, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(hinweis, lv_pct(100));
    lv_obj_set_style_text_font(hinweis, schrift_text(20), 0);
    lv_obj_set_style_text_color(hinweis, lv_color_hex(FARBE_LEISE), 0);
    lv_obj_set_style_pad_top(hinweis, 12, 0);

    /* --- Tastatur */
    s_kb = lv_keyboard_create(s_scr);
    lv_obj_set_size(s_kb, lv_pct(100), tastatur_h());
    lv_obj_align(s_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_map(s_kb, LV_KEYBOARD_MODE_TEXT_LOWER, kb_klein, kb_ctrl);
    lv_keyboard_set_map(s_kb, LV_KEYBOARD_MODE_TEXT_UPPER, kb_gross, kb_ctrl);
    lv_obj_set_style_text_font(s_kb, schrift_text(30), 0);
    lv_obj_set_style_text_font(s_kb, schrift_text(30), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(s_kb, lv_color_hex(0x1c2128), 0);
    lv_obj_set_style_pad_all(s_kb, 8, 0);
    lv_obj_set_style_pad_gap(s_kb, 8, 0);
    lv_obj_set_style_bg_color(s_kb, lv_color_hex(FARBE_FELD), LV_PART_ITEMS);
    lv_obj_set_style_text_color(s_kb, lv_color_hex(FARBE_TEXT), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(s_kb, lv_color_hex(FARBE_TASTE_SONDER), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(s_kb, lv_color_hex(FARBE_TEXT), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(s_kb, lv_color_hex(FARBE_AKZENT), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_radius(s_kb, 10, LV_PART_ITEMS);
    lv_obj_set_style_border_width(s_kb, 0, LV_PART_ITEMS);
    lv_obj_set_style_shadow_width(s_kb, 0, LV_PART_ITEMS);
    lv_obj_add_event_cb(s_kb, tastatur_event, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(s_kb, tastatur_event, LV_EVENT_CANCEL, NULL);
    lv_keyboard_set_textarea(s_kb, NULL);
    lv_obj_add_flag(s_kb, LV_OBJ_FLAG_HIDDEN);

    lv_screen_load(s_scr);
    ESP_LOGI(TAG, "Einrichtungsseite geoeffnet");

    wlan_suchen(suche_fertig);
}
