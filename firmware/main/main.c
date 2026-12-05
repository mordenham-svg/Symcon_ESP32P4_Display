/*
 * Wanddisplay – Grundfirmware
 *  Waveshare ESP32-P4-WIFI6-Touch-LCD-5 + HLK-LD2410C
 *
 *  - LVGL-Oberflaeche mit zwei Lichttastern
 *  - Radar erkennt Personen -> Hintergrundbeleuchtung blendet ein
 *  - nach CONFIG_WD_TIMEOUT_S ohne Person und ohne Beruehrung blendet sie aus
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "lvgl.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"

#include "radar_ld2410.h"
#include "steuerung.h"
#include "ui.h"

static const char *TAG = "wanddisplay";

#define TAKT_MS 20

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
        return r->zustand != RADAR_KEIN_ZIEL && r->abstand_cm <= CONFIG_WD_RADAR_MAX_CM;
    }
    return r->out_pin;   /* Rueckfall: nur der OUT-Pin ist angeschlossen */
}

/* Steuert die Helligkeit: Einblenden bei Person/Beruehrung, Ausblenden nach Timeout */
static void anzeige_task(void *arg)
{
    const int schritte = CONFIG_WD_FADE_MS / TAKT_MS > 0 ? CONFIG_WD_FADE_MS / TAKT_MS : 1;
    const float schritt = (float)(CONFIG_WD_HELL_AN - CONFIG_WD_HELL_RUHE) / schritte;

    float hell = CONFIG_WD_HELL_AN;
    int gesetzt = -1;
    int64_t letzte_aktivitaet = esp_timer_get_time();
    bool war_aktiv = true;
    int zaehler = 0;

    while (true) {
        radar_daten_t r;
        radar_lesen(&r);
        bool da = person_da(&r);

        uint32_t inaktiv_ms = UINT32_MAX;
        if (bsp_display_lock(100)) {
            inaktiv_ms = lv_display_get_inactive_time(NULL);
            if (++zaehler >= 500 / TAKT_MS) {          /* Statuszeile 2x pro Sekunde */
                zaehler = 0;
                ui_radar_anzeigen(&r, da);
            }
            bsp_display_unlock();
        }

        int64_t jetzt = esp_timer_get_time();
        if (da || inaktiv_ms < TAKT_MS * 5) {
            letzte_aktivitaet = jetzt;
        }
        bool aktiv = (jetzt - letzte_aktivitaet) < (int64_t)CONFIG_WD_TIMEOUT_S * 1000000;

        if (aktiv != war_aktiv) {
            ESP_LOGI(TAG, "Anzeige %s", aktiv ? "an" : "in Ruhe");
            if (bsp_display_lock(100)) {
                ui_sperre(!aktiv);   /* im Ruhezustand weckt die erste Beruehrung nur */
                bsp_display_unlock();
            }
            war_aktiv = aktiv;
        }

        /* sanft ueberblenden */
        float ziel = aktiv ? CONFIG_WD_HELL_AN : CONFIG_WD_HELL_RUHE;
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
    bsp_display_brightness_set(CONFIG_WD_HELL_AN);

    steuerung_init();

    bsp_display_lock(-1);
    ui_erstellen();
    bsp_display_unlock();

    radar_start();
    xTaskCreate(anzeige_task, "anzeige", 4096, NULL, 4, NULL);

    ESP_LOGI(TAG, "gestartet");
}
