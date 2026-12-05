#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_lv_adapter.h"

/*
 * Zugriff auf LVGL aus anderen Tasks.
 *
 * Nicht bsp_display_lock() benutzen: das Board-Paket gibt dort den
 * esp_err_t des Adapters als bool zurueck, ein erfolgreiches Sperren
 * (ESP_OK = 0) kommt also als "false" an.
 */
static inline bool anzeige_sperren(int32_t timeout_ms)
{
    return esp_lv_adapter_lock(timeout_ms) == ESP_OK;
}

static inline void anzeige_freigeben(void)
{
    esp_lv_adapter_unlock();
}
