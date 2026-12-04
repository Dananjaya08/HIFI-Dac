#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define PEQ_MAX_BANDS 15

typedef enum {
    PEQ_PEAKING = 0,
    PEQ_LOW_SHELF,
    PEQ_HIGH_SHELF,
    PEQ_LOW_PASS,
    PEQ_HIGH_PASS,
} peq_type_t;

typedef struct {
    uint8_t type;       // peq_type_t
    bool enabled;
    float freq;         // 20.0 .. 20000.0 Hz
    float gain_db;      // -12.0 .. +12.0 dB
    float q;            // 0.3 .. 10.0
} peq_band_t;

typedef struct {
    bool enabled;
    float width;        // 0.0 (mono) .. 1.0 (normal) .. 1.6 (wide)
    float crossfeed;    // 0.0 (off) .. 0.6 (natural headphone crossfeed)
} soundstage_cfg_t;

typedef struct {
    char name[24];
    float preamp_db;
    peq_band_t bands[PEQ_MAX_BANDS];
    soundstage_cfg_t stage;
} dsp_preset_t;

typedef struct {
    uint32_t dsp_avg_us;
    uint32_t dsp_max_us;
    uint32_t dsp_budget_us;
    uint32_t rebuild_max_us;
    uint32_t last_frames;
    uint32_t rebuild_count;
    uint32_t load_max_permille;
    uint32_t frames_max;
} dsp_engine_timing_t;

void dsp_engine_init(uint32_t sample_rate);
void dsp_engine_set_sample_rate(uint32_t sample_rate);

void dsp_engine_apply_preset(const dsp_preset_t *preset);
void dsp_engine_get_preset(dsp_preset_t *out_preset);

void dsp_engine_set_band(uint8_t band_idx, const peq_band_t *band);
void dsp_engine_set_preamp(float preamp_db);
void dsp_engine_set_stage(const soundstage_cfg_t *stage);
void dsp_engine_set_channel_gains(float left_gain, float right_gain);
void dsp_engine_get_timing(dsp_engine_timing_t *timing, bool reset_max);

// Process interleaved 24-bit-in-32-bit stereo samples in-place on Core 1
void dsp_engine_process_i32(int32_t *interleaved_lr, size_t num_frames);
