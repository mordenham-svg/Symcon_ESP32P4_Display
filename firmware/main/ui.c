/*
 * Oberflaeche: Hochformat 720 x 1280
 *  - Kopfzeile mit Radarstatus
 *  - zwei grosse Lichttaster (ersetzen den Doppelschalter)
 */
#include "ui.h"
#include "steuerung.h"
#include "lvgl.h"

#define FARBE_HINTERGRUND lv_color_hex(0x101418)
#define FARBE_TASTER_AUS  lv_color_hex(0x2a3038)
#define FARBE_TASTER_AN   lv_color_hex(0xf2b33d)
#define FARBE_TEXT        lv_color_hex(0xe8eaed)
#define FARBE_TEXT_LEISE  lv_color_hex(0x8a939e)

static lv_obj_t *s_taster[STEUERUNG_KANAELE];
static lv_obj_t *s_radar_label;
static lv_obj_t *s_sperre;

static void taster_event(lv_event_t *e)
{
    lv_obj_t *btn = lv_event_get_target(e);
    int kanal = (int)(intptr_t)lv_event_get_user_data(e);
    steuerung_schalten(kanal, lv_obj_has_state(btn, LV_STATE_CHECKED));
}

static lv_obj_t *taster_erstellen(lv_obj_t *eltern, int kanal)
{
    lv_obj_t *btn = lv_button_create(eltern);
    lv_obj_set_width(btn, lv_pct(100));
    lv_obj_set_flex_grow(btn, 1);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CHECKABLE);
    lv_obj_set_style_radius(btn, 36, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_bg_color(btn, FARBE_TASTER_AUS, 0);
    lv_obj_set_style_bg_color(btn, FARBE_TASTER_AN, LV_STATE_CHECKED);
    lv_obj_set_style_text_color(btn, FARBE_TEXT, 0);
    lv_obj_set_style_text_color(btn, lv_color_hex(0x1a1a1a), LV_STATE_CHECKED);
    lv_obj_add_event_cb(btn, taster_event, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)kanal);

    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *symbol = lv_label_create(btn);
    lv_label_set_text(symbol, LV_SYMBOL_POWER);
    lv_obj_set_style_text_font(symbol, &lv_font_montserrat_48, 0);

    lv_obj_t *text = lv_label_create(btn);
    lv_label_set_text_fmt(text, "Licht %d", kanal + 1);
    lv_obj_set_style_text_font(text, &lv_font_montserrat_40, 0);
    return btn;
}

static void sperre_event(lv_event_t *e)
{
    /* Beruehrung wird nur geschluckt; das Wecken erledigt main.c ueber die Inaktivitaetszeit */
    (void)e;
}

void ui_erstellen(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, FARBE_HINTERGRUND, 0);
    lv_obj_set_style_pad_all(scr, 32, 0);
    lv_obj_set_style_pad_row(scr, 32, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    /* Kopfzeile */
    lv_obj_t *kopf = lv_obj_create(scr);
    lv_obj_remove_style_all(kopf);
    lv_obj_set_size(kopf, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(kopf, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(kopf, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *titel = lv_label_create(kopf);
    lv_label_set_text(titel, "Wohnzimmer");
    lv_obj_set_style_text_font(titel, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(titel, FARBE_TEXT, 0);

    s_radar_label = lv_label_create(kopf);
    lv_label_set_text(s_radar_label, "Radar: --");
    lv_obj_set_style_text_font(s_radar_label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_radar_label, FARBE_TEXT_LEISE, 0);

    for (int i = 0; i < STEUERUNG_KANAELE; i++) {
        s_taster[i] = taster_erstellen(scr, i);
    }

    /* Unsichtbare Sperrflaeche ueber allem */
    s_sperre = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_sperre);
    lv_obj_set_size(s_sperre, lv_pct(100), lv_pct(100));
    lv_obj_add_flag(s_sperre, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_sperre, sperre_event, LV_EVENT_CLICKED, NULL);
    lv_obj_add_flag(s_sperre, LV_OBJ_FLAG_HIDDEN);
}

void ui_radar_anzeigen(const radar_daten_t *r, bool anwesend)
{
    if (r->daten_ok) {
        if (r->zustand == RADAR_KEIN_ZIEL) {
            lv_label_set_text(s_radar_label, "Radar: niemand");
        } else {
            lv_label_set_text_fmt(s_radar_label, "Radar: %s %d.%02d m",
                                  anwesend ? "da" : "fern",
                                  r->abstand_cm / 100, r->abstand_cm % 100);
        }
    } else {
        lv_label_set_text_fmt(s_radar_label, "Radar: keine Daten%s", r->out_pin ? " (OUT an)" : "");
    }
}

void ui_licht_setzen(int kanal, bool an)
{
    if (kanal < 0 || kanal >= STEUERUNG_KANAELE) {
        return;
    }
    if (an) {
        lv_obj_add_state(s_taster[kanal], LV_STATE_CHECKED);
    } else {
        lv_obj_remove_state(s_taster[kanal], LV_STATE_CHECKED);
    }
}

void ui_sperre(bool aktiv)
{
    if (aktiv) {
        lv_obj_remove_flag(s_sperre, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_sperre, LV_OBJ_FLAG_HIDDEN);
    }
}
