/*
 * Wanddisplay
 *  Waveshare ESP32-P4-WIFI6-Touch-LCD-5, -4B oder -LCD-7/8/10.1 (siehe board.h)
 *  + HLK-LD2410C, angebunden an IP-Symcon (MQTT)
 *
 *  - Oberflaeche (Seiten, Raster, Kacheln) kommt vom Symcon-Modul "Wanddisplay"
 *  - Radar erkennt Personen -> Hintergrundbeleuchtung blendet ein, Meldung an Symcon
 *  - Aufwecken durch das Radar ODER eine Beruehrung (die erste Beruehrung im
 *    Ruhezustand weckt nur und loest keine Kachel aus)
 *  - nach der Nachlaufzeit ohne Person und ohne Beruehrung blendet sie aus
 *  - beim ersten Start erscheint die Einrichtungsseite (WLAN, MQTT)
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "nvs_flash.h"
#include "lvgl.h"
#include "bsp/esp-bsp.h"
#include "anzeige_lock.h"
#include "bsp/display.h"

#include "board.h"
#include "einrichtung.h"
#include "einstellungen.h"
#include "mqtt_anbindung.h"
#include "radar_ld2410.h"
#include "ui.h"
#include "wlan.h"
#include "zugang.h"
#include "web.h"

static const char *TAG = "wanddisplay";

#define TAKT_MS 20

einstellungen_t g_einst = {
    .timeout_s = CONFIG_WD_TIMEOUT_S,
    .hell_an   = CONFIG_WD_HELL_AN,
    .hell_ruhe = CONFIG_WD_HELL_RUHE,
    .radar_cm  = CONFIG_WD_RADAR_MAX_CM,
};

static void nvs_starten(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}

static bool person_da(const radar_daten_t *r)
{
    if (r->daten_ok) {
        return r->zustand != RADAR_KEIN_ZIEL && r->abstand_cm <= g_einst.radar_cm;
    }
    return r->out_pin;   /* Rueckfall: nur der OUT-Pin ist angeschlossen */
}

/* Helligkeit, Anwesenheit und Statuszeile */
static void anzeige_task(void *arg)
{
    float hell = g_einst.hell_an;
    int gesetzt = -1;
    int64_t letzte_aktivitaet = esp_timer_get_time();
    bool war_aktiv = true;
    bool war_da = false;
    bool war_mqtt = false;
    int zaehler = 0;
    int lock_fehler = 0;

    while (true) {
        radar_daten_t r;
        radar_lesen(&r);
        bool da = person_da(&r);

        /* Anwesenheit an Symcon melden (bei Aenderung und nach Neuverbindung) */
        bool mqtt = mqtt_verbunden();
        if (mqtt && (da != war_da || !war_mqtt)) {
            mqtt_anwesenheit(da);
        }
        war_da = da;
        war_mqtt = mqtt;

        uint32_t inaktiv_ms = UINT32_MAX;
        if (!anzeige_sperren(100)) {
            /* Diagnose: haengt die Oberflaeche? (jeder Fehlversuch dauert ~120 ms) */
            if (++lock_fehler % 40 == 0) {
                ESP_LOGW(TAG, "Oberflaeche seit ca. %d s blockiert", lock_fehler * (TAKT_MS + 100) / 1000);
#if CONFIG_FREERTOS_USE_STATS_FORMATTING_FUNCTIONS
                static char liste[1536];
                vTaskList(liste);
                printf("Task           Zust Prio Stack Nr Kern\n%s", liste);
#endif
            }
        } else {
            lock_fehler = 0;
            inaktiv_ms = lv_display_get_inactive_time(NULL);
            if (++zaehler >= 500 / TAKT_MS) {          /* Statuszeile 2x pro Sekunde */
                zaehler = 0;
                ui_status_anzeigen(wlan_verbunden(), mqtt, &r, da);
            }
            anzeige_freigeben();
        }

        /* Wecken: Person vom Radar erkannt oder Display beruehrt */
        int64_t jetzt = esp_timer_get_time();
        bool beruehrt = inaktiv_ms < TAKT_MS * 5;
        if (da || beruehrt) {
            if (!war_aktiv) {
                ESP_LOGI(TAG, "geweckt durch %s", beruehrt ? "Beruehrung" : "Radar");
            }
            letzte_aktivitaet = jetzt;
        }
        bool aktiv = (jetzt - letzte_aktivitaet) < (int64_t)g_einst.timeout_s * 1000000;

        if (aktiv != war_aktiv) {
            ESP_LOGI(TAG, "Anzeige %s", aktiv ? "an" : "in Ruhe");
            if (anzeige_sperren(100)) {
                ui_sperre(!aktiv);   /* im Ruhezustand weckt die erste Beruehrung nur */
                anzeige_freigeben();
            }
            war_aktiv = aktiv;
        }

        /* ueberblenden: schnell ein, sanft aus */
        int dauer = aktiv ? CONFIG_WD_FADE_AN_MS : CONFIG_WD_FADE_MS;
        int schritte = dauer / TAKT_MS > 0 ? dauer / TAKT_MS : 1;
        float schritt = (float)(g_einst.hell_an - g_einst.hell_ruhe) / schritte;
        if (schritt < 0.5f) {
            schritt = 0.5f;
        }
        float ziel = aktiv ? g_einst.hell_an : g_einst.hell_ruhe;
        if (hell < ziel) {
            hell = (hell + schritt > ziel) ? ziel : hell + schritt;
        } else if (hell > ziel) {
            hell = (hell - schritt < ziel) ? ziel : hell - schritt;
        }
        if ((int)hell != gesetzt) {
            gesetzt = (int)hell;
            bsp_display_brightness_set(gesetzt);
        }

        vTaskDelay(pdMS_TO_TICKS(TAKT_MS));
    }
}

/*
 * Drehung der Anzeige. Die Panels sind nativ hochkant; quer = 90 Grad im
 * Uhrzeigersinn, mit WD_ROTATE_180 jeweils 180 Grad mehr (180 bzw. 270).
 * Der Adapter legt die Drehung beim Start fest (Bildpuffer, logische
 * Aufloesung); eine Aenderung wird deshalb mit einem Neustart wirksam.
 */
static esp_lv_adapter_rotation_t drehung_bestimmen(bool quer)
{
    int grad = quer ? 90 : 0;
#if CONFIG_WD_ROTATE_180
    grad += 180;
#endif
    switch (grad) {
    case 90:  return ESP_LV_ADAPTER_ROTATE_90;
    case 180: return ESP_LV_ADAPTER_ROTATE_180;
    case 270: return ESP_LV_ADAPTER_ROTATE_270;
    default:  return ESP_LV_ADAPTER_ROTATE_0;
    }
}

/*
 * Touch-Koordinaten passend zur Drehung. Der Adapter dreht nur das Bild,
 * der Touch-Treiber (esp_lcd_touch) liefert Panel-Koordinaten (x 0..Breite,
 * y 0..Hoehe) und rechnet erst spiegeln, dann tauschen:
 *   90:  Bild px = B-1-ly, py = lx  ->  lx = py,     ly = B-px   (mirror_x + swap)
 *   180: px = B-1-lx, py = H-1-ly   ->  mirror_x + mirror_y
 *   270: px = ly, py = H-1-lx       ->  lx = H-py,   ly = px     (mirror_y + swap)
 */
static void touch_ausrichten(esp_lv_adapter_rotation_t drehung, bsp_display_cfg_t *cfg)
{
    cfg->touch_flags.swap_xy = (drehung == ESP_LV_ADAPTER_ROTATE_90 || drehung == ESP_LV_ADAPTER_ROTATE_270);
    cfg->touch_flags.mirror_x = (drehung == ESP_LV_ADAPTER_ROTATE_90 || drehung == ESP_LV_ADAPTER_ROTATE_180);
    cfg->touch_flags.mirror_y = (drehung == ESP_LV_ADAPTER_ROTATE_180 || drehung == ESP_LV_ADAPTER_ROTATE_270);
}

void app_main(void)
{
    nvs_starten();
    bool eingerichtet = zugang_laden();
    web_ota_pruefen();

    /* Ausrichtung: gespeicherte Vorgabe von Symcon, sonst Standard aus menuconfig.
     * Quadratische Displays (lcd4b) werden nie gedreht. */
#if CONFIG_WD_AUSRICHTUNG_QUER
    g_einst.quer = ausrichtung_laden(true);
#else
    g_einst.quer = ausrichtung_laden(false);
#endif
    if (BOARD_BREITE == BOARD_HOEHE && g_einst.quer) {
        ESP_LOGW(TAG, "quadratisches Display: Ausrichtung quer wird ignoriert");
        g_einst.quer = false;
    }

    bsp_display_cfg_t cfg = {
        .lv_adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG(),
        .rotation = drehung_bestimmen(g_einst.quer),
        /* TRIPLE_PARTIAL unterstuetzt 90/270 Grad (braucht 3 DPI-Bildpuffer,
         * CONFIG_BSP_LCD_DPI_BUFFER_NUMS=3); gedreht wird beim Kopieren in den
         * Bildpuffer, LVGL zeichnet direkt in der gedrehten Aufloesung. */
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_TRIPLE_PARTIAL,
    };
    touch_ausrichten(cfg.rotation, &cfg);
#if BOARD_BL_EN_GPIO >= 0
    /* 4B: Freigabe der Hintergrundbeleuchtung setzt das Board-Paket nicht selbst */
    gpio_config_t bl_en = {
        .pin_bit_mask = 1ULL << BOARD_BL_EN_GPIO,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&bl_en);
    gpio_set_level(BOARD_BL_EN_GPIO, 1);
#endif
    ESP_LOGI(TAG, "Board %s (%s), Ausrichtung %s, Drehung %d Grad",
             BOARD_MODELL, BOARD_NAME, g_einst.quer ? "quer" : "hoch", (int)cfg.rotation);
    bsp_display_start_with_config(&cfg);
    bsp_display_brightness_set(g_einst.hell_an);

    anzeige_sperren(-1);
    ui_erstellen();
    anzeige_freigeben();

    radar_start();
    xTaskCreate(anzeige_task, "anzeige", 4096, NULL, 4, NULL);

    if (eingerichtet) {
        wlan_start(g_zugang.ssid, g_zugang.wlan_pass);
        mqtt_start();
    } else {
        /* erster Start: WLAN nur fuer die Netzsuche, dann Einrichtungsseite */
        wlan_start("", "");
        ESP_LOGI(TAG, "oeffne Einrichtung");
        anzeige_sperren(-1);
        einrichtung_oeffnen(false);
        anzeige_freigeben();
    }

    ESP_LOGI(TAG, "gestartet");
}
