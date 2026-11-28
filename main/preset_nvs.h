#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "dsp_engine.h"

#define PRESET_MAX_COUNT 10

esp_err_t preset_nvs_init(void);
uint8_t preset_nvs_get_active_id(void);
esp_err_t preset_nvs_load(uint8_t id, dsp_preset_t *out_preset);
esp_err_t preset_nvs_save(uint8_t id, const dsp_preset_t *preset);
esp_err_t preset_nvs_get_name(uint8_t id, char *out_name, size_t max_len);
