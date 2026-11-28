#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    uint32_t sample_rate;
    bool streaming;
    float vol_db;
    int mute;
} cdc_audio_status_t;

// Process one newline-terminated JSON line and return a malloc'd JSON response string (caller must free)
char *cdc_protocol_handle_line(const char *json_line, const cdc_audio_status_t *status);
