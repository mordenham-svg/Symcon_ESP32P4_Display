#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <ctype.h>
#include "schrift.h"
#include "fa_symbole.h"
#include "esp_log.h"

static const char *TAG = "schrift";

extern const uint8_t montserrat_start[] asm("_binary_Montserrat_Medium_ttf_start");
extern const uint8_t montserrat_end[]   asm("_binary_Montserrat_Medium_ttf_end");
extern const uint8_t fa_start[]         asm("_binary_fa_solid_900_ttf_start");
extern const uint8_t fa_end[]           asm("_binary_fa_solid_900_ttf_end");

#define MAX_GROESSEN 24

typedef struct {
    int pixel;
    lv_font_t *font;
} cache_t;

static cache_t s_text[MAX_GROESSEN];
static cache_t s_symbol[MAX_GROESSEN];

static lv_font_t *erzeugen(cache_t *c, const uint8_t *start, const uint8_t *ende, int pixel)
{
    for (int i = 0; i < MAX_GROESSEN; i++) {
        if (c[i].font && c[i].pixel == pixel) {
            return c[i].font;
        }
    }
    for (int i = 0; i < MAX_GROESSEN; i++) {
        if (!c[i].font) {
            c[i].font = lv_tiny_ttf_create_data_ex(start, ende - start, pixel, LV_FONT_KERNING_NONE, 192);
            c[i].pixel = pixel;
            if (!c[i].font) {
                ESP_LOGE(TAG, "Schrift %d px konnte nicht erzeugt werden", pixel);
            }
            return c[i].font;
        }
    }
    ESP_LOGW(TAG, "zu viele Schriftgroessen, nutze %d px", c[MAX_GROESSEN - 1].pixel);
    return c[MAX_GROESSEN - 1].font;
}

const lv_font_t *schrift_symbol(int pixel)
{
    lv_font_t *f = erzeugen(s_symbol, fa_start, fa_end, pixel);
    return f ? f : LV_FONT_DEFAULT;
}

const lv_font_t *schrift_text(int pixel)
{
    lv_font_t *f = erzeugen(s_text, montserrat_start, montserrat_end, pixel);
    if (!f) {
        return LV_FONT_DEFAULT;
    }
    /* Symbole im Text (z. B. LV_SYMBOL_WIFI) kommen aus Font Awesome */
    if (!f->fallback) {
        f->fallback = schrift_symbol(pixel);
    }
    return f;
}

/* klassische Symcon-Symbolnamen (bis Version 7) -> Font-Awesome-Namen */
static const struct { const char *symcon; const char *fa; } KLASSISCH[] = {
    {"alert", "triangle-exclamation"}, {"battery", "battery-full"}, {"bulb", "lightbulb"},
    {"camera", "camera"}, {"car", "car"}, {"climate", "temperature-half"}, {"clock", "clock"},
    {"cloud", "cloud"}, {"door", "door-open"}, {"electricity", "bolt"}, {"euro", "euro-sign"},
    {"fan", "fan"}, {"flame", "fire"}, {"flag", "flag"}, {"garage", "warehouse"},
    {"gauge", "gauge"}, {"gear", "gear"}, {"graph", "chart-line"}, {"heating", "fire"},
    {"hourglass", "hourglass-half"}, {"information", "circle-info"}, {"intensity", "sun"},
    {"key", "key"}, {"leaf", "leaf"}, {"light", "lightbulb"}, {"lock", "lock"},
    {"mail", "envelope"}, {"moon", "moon"}, {"motion", "person-walking"}, {"music", "music"},
    {"network", "network-wired"}, {"plug", "plug"}, {"power", "power-off"},
    {"rainfall", "cloud-rain"}, {"shower", "shower"}, {"shutter", "window-maximize"},
    {"sleep", "bed"}, {"snow", "snowflake"}, {"speaker", "volume-high"}, {"sun", "sun"},
    {"temperature", "temperature-half"}, {"tree", "tree"}, {"tv", "tv"},
    {"ventilation", "fan"}, {"window", "window-maximize"}, {"wind", "wind"},
    {"drops", "droplet"}, {"humidity", "droplet"}, {"presence", "person"},
};

static int vergleich(const void *a, const void *b)
{
    return strcmp((const char *)a, ((const fa_symbol_t *)b)->name);
}

static uint16_t suchen(const char *name)
{
    const fa_symbol_t *t = bsearch(name, FA_SYMBOLE, sizeof(FA_SYMBOLE) / sizeof(FA_SYMBOLE[0]),
                                   sizeof(FA_SYMBOLE[0]), vergleich);
    return t ? t->cp : 0;
}

bool schrift_symbol_utf8(const char *name, char out[5])
{
    out[0] = 0;
    if (!name || !name[0]) {
        return false;
    }
    /* klein schreiben, Praefixe wie "fa-" / "fa-solid " entfernen */
    char n[64];
    size_t i = 0;
    const char *p = strrchr(name, ' ');
    p = p ? p + 1 : name;
    if (strncasecmp(p, "fa-", 3) == 0) {
        p += 3;
    }
    for (; p[i] && i < sizeof(n) - 1; i++) {
        n[i] = (char)tolower((unsigned char)p[i]);
    }
    n[i] = 0;

    uint16_t cp = suchen(n);
    if (!cp) {
        for (size_t k = 0; k < sizeof(KLASSISCH) / sizeof(KLASSISCH[0]); k++) {
            if (strcmp(n, KLASSISCH[k].symcon) == 0) {
                cp = suchen(KLASSISCH[k].fa);
                break;
            }
        }
    }
    if (!cp) {
        ESP_LOGW(TAG, "unbekanntes Symbol \"%s\"", name);
        return false;
    }
    out[0] = (char)(0xE0 | (cp >> 12));
    out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[2] = (char)(0x80 | (cp & 0x3F));
    out[3] = 0;
    return true;
}
