#pragma once

#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

#define I2S_PIN_BCK   12
#define I2S_PIN_WS    13
#define I2S_PIN_DO    14

esp_err_t i2s_audio_init(uint32_t sample_rate);
esp_err_t i2s_audio_set_rate(uint32_t sample_rate);
uint32_t i2s_audio_get_rate(void);
esp_err_t i2s_audio_write(const void *src, size_t size, size_t *bytes_written, uint32_t timeout_ms);
uint32_t i2s_audio_get_completed_dma_frames(void);
void i2s_audio_reset_completed_dma_buffers(void);
