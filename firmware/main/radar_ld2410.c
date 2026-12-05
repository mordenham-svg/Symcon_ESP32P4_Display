/*
 * HLK-LD2410C: liest die zyklischen Berichtsrahmen (Standard: 256000 Baud, 8N1).
 *
 * Rahmen:  F4 F3 F2 F1 | Laenge (2 Byte LE) | Daten | F8 F7 F6 F5
 * Daten:   [0] Typ (0x02 Basis, 0x01 Engineering)  [1] 0xAA
 *          [2] Zielzustand  [3..4] Abstand bewegt  [5] Energie bewegt
 *          [6..7] Abstand statisch  [8] Energie statisch  [9..10] Erkennungsabstand
 */
#include <string.h>
#include "radar_ld2410.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "radar";

#define RX_PUFFER 512

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static radar_daten_t s_daten;
static int64_t s_letztes_paket_us;

static void rahmen_auswerten(const uint8_t *d, size_t len)
{
    if (len < 11 || d[1] != 0xAA) {
        return;
    }
    radar_daten_t neu = {
        .zustand             = (radar_zustand_t)(d[2] & 0x03),
        .abstand_bewegt_cm   = (uint16_t)(d[3] | (d[4] << 8)),
        .energie_bewegt      = d[5],
        .abstand_statisch_cm = (uint16_t)(d[6] | (d[7] << 8)),
        .energie_statisch    = d[8],
        .abstand_cm          = (uint16_t)(d[9] | (d[10] << 8)),
    };
    portENTER_CRITICAL(&s_lock);
    neu.out_pin = s_daten.out_pin;
    s_daten = neu;
    s_letztes_paket_us = esp_timer_get_time();
    portEXIT_CRITICAL(&s_lock);
}

/* Zustandsautomat: nimmt Byte fuer Byte und erkennt komplette Rahmen */
static void byte_verarbeiten(uint8_t b)
{
    static const uint8_t KOPF[4] = {0xF4, 0xF3, 0xF2, 0xF1};
    static const uint8_t ENDE[4] = {0xF8, 0xF7, 0xF6, 0xF5};
    static uint8_t f[64];
    static size_t n = 0;
    static size_t soll = 0;

    if (n < 4) {
        if (b == KOPF[n]) {
            f[n++] = b;
        } else {
            n = (b == KOPF[0]) ? 1 : 0;
            f[0] = b;
        }
        return;
    }

    f[n++] = b;
    if (n == 6) {
        soll = 6 + (size_t)(f[4] | (f[5] << 8)) + 4;
        if (soll > sizeof(f) || soll < 6 + 11 + 4) {
            n = 0;              /* Kommando-Antwort oder Unsinn -> verwerfen */
        }
        return;
    }
    if (n > 6 && n == soll) {
        if (memcmp(&f[soll - 4], ENDE, 4) == 0) {
            rahmen_auswerten(&f[6], soll - 10);
        }
        n = 0;
    }
}

static void radar_task(void *arg)
{
    uint8_t puffer[128];
    while (true) {
        int len = uart_read_bytes(CONFIG_WD_RADAR_UART_NUM, puffer, sizeof(puffer), pdMS_TO_TICKS(50));
        for (int i = 0; i < len; i++) {
            byte_verarbeiten(puffer[i]);
        }
#if CONFIG_WD_RADAR_OUT_GPIO >= 0
        bool pegel = gpio_get_level(CONFIG_WD_RADAR_OUT_GPIO);
        portENTER_CRITICAL(&s_lock);
        s_daten.out_pin = pegel;
        portEXIT_CRITICAL(&s_lock);
#endif
    }
}

esp_err_t radar_start(void)
{
    const uart_config_t cfg = {
        .baud_rate  = CONFIG_WD_RADAR_BAUD,
        .data_bits  = UART_DATA_8_BITS,
        .parity     = UART_PARITY_DISABLE,
        .stop_bits  = UART_STOP_BITS_1,
        .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(CONFIG_WD_RADAR_UART_NUM, RX_PUFFER, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(CONFIG_WD_RADAR_UART_NUM, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(CONFIG_WD_RADAR_UART_NUM, CONFIG_WD_RADAR_TX_GPIO, CONFIG_WD_RADAR_RX_GPIO,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

#if CONFIG_WD_RADAR_OUT_GPIO >= 0
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << CONFIG_WD_RADAR_OUT_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));
#endif

    xTaskCreate(radar_task, "radar", 3072, NULL, 5, NULL);
    ESP_LOGI(TAG, "LD2410C an UART%d (RX=%d, TX=%d, OUT=%d)", CONFIG_WD_RADAR_UART_NUM,
             CONFIG_WD_RADAR_RX_GPIO, CONFIG_WD_RADAR_TX_GPIO, CONFIG_WD_RADAR_OUT_GPIO);
    return ESP_OK;
}

void radar_lesen(radar_daten_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_daten;
    int64_t alter = esp_timer_get_time() - s_letztes_paket_us;
    portEXIT_CRITICAL(&s_lock);
    out->daten_ok = (s_letztes_paket_us != 0) && (alter < 1000000);
}
