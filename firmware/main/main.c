/*
 * Wanddisplay
 *  Waveshare ESP32-P4-WIFI6-Touch-LCD-5 + HLK-LD2410C, angebunden an IP-Symcon (MQTT)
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
#include "nvs_flash.h"
#include "lvgl.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"

#include "einrichtung.h"
#include "einstellungen.h"
#include "mqtt_anbindung.h"
#include "radar_ld2410.h"
#include "ui.h"
#include "wlan.h"
#include "zugang.h"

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
        if (bsp_display_lock(100)) {
            inaktiv_ms = lv_display_get_inactive_time(NULL);
            if (++zaehler >= 500 / TAKT_MS) {          /* Statuszeile 2x pro Sekunde */
                zaehler = 0;
                ui_status_anzeigen(wlan_verbunden(), mqtt, &r, da);
            }
            bsp_display_unlock();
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
            if (bsp_display_lock(100)) {
                ui_sperre(!aktiv);   /* im Ruhezustand weckt die erste Beruehrung nur */
                bsp_display_unlock();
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

void app_main(void)
{
    nvs_starten();
    bool eingerichtet = zugang_laden();

    bsp_display_cfg_t cfg = {
        .lv_adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG(),
#if CONFIG_WD_ROTATE_180
        .rotation = ESP_LV_ADAPTER_ROTATE_180,
#else
        .rotation = ESP_LV_ADAPTER_ROTATE_0,
#endif
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_TRIPLE_PARTIAL,
        .touch_flags = {
            .swap_xy = 0,
            .mirror_x = 0,
            .mirror_y = 0,
        },
    };
    bsp_display_start_with_config(&cfg);
    bsp_display_brightness_set(g_einst.hell_an);

    bsp_display_lock(-1);
    ui_erstellen();
    bsp_display_unlock();

    radar_start();
    xTaskCreate(anzeige_task, "anzeige", 4096, NULL, 4, NULL);

    if (eingerichtet) {
        wlan_start(g_zugang.ssid, g_zugang.wlan_pass);
        mqtt_start();
    } else {
        /* erster Start: WLAN nur fuer die Netzsuche, dann Einrichtungsseite */
        wlan_start("", "");
        bsp_display_lock(-1);
        einrichtung_oeffnen(false);
        bsp_display_unlock();
    }

    ESP_LOGI(TAG, "gestartet");
}
