#include "dsp_engine.h"
#include "dsps_biquad.h"
#include "esp_cpu.h"
#include "esp_log.h"
#include "esp_private/esp_clk.h"
#include "freertos/FreeRTOS.h"
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const char *TAG = "dsp_engine";

#define DSP_MAX_BLOCK_FRAMES 256

// Target configuration is shared with control tasks; runtime state stays on Core 1.
static dsp_preset_t pending_cfg;
static portMUX_TYPE pending_cfg_mux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t pending_cfg_version;
static uint32_t applied_cfg_version;
static uint32_t active_sample_rate = 48000;
static bool sr_dirty;
static portMUX_TYPE output_gain_mux = portMUX_INITIALIZER_UNLOCKED;
static float output_gain_l = 1.0f;
static float output_gain_r = 1.0f;

// Core 1 runtime DSP state (Internal SRAM)
static float biquad_coeffs[PEQ_MAX_BANDS][5];
static float biquad_w_l[PEQ_MAX_BANDS][2];
static float biquad_w_r[PEQ_MAX_BANDS][2];
static bool band_active[PEQ_MAX_BANDS];
static float preamp_linear = 1.0f;
static soundstage_cfg_t active_stage = { .enabled = false, .width = 1.0f, .crossfeed = 0.0f };

// Crossfeed 1st-order LPF state (~700 Hz)
static float cf_lp_a = 0.0f;
static float cf_lp_l = 0.0f;
static float cf_lp_r = 0.0f;

// Scratch buffers for de-interleaved float processing (Internal SRAM)
static float buf_l[DSP_MAX_BLOCK_FRAMES];
static float buf_r[DSP_MAX_BLOCK_FRAMES];

static uint32_t dsp_avg_us_x16;
static uint32_t dsp_max_us;
static uint32_t dsp_last_frames;
static uint32_t dsp_last_budget_us;
static uint32_t dsp_rebuild_max_us;
static uint32_t dsp_rebuild_count;
static uint32_t dsp_timing_initialized;
static uint32_t dsp_load_max_permille;
static uint32_t dsp_frames_max;

static float clampf(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static uint32_t cycles_to_us(uint32_t cycles, uint32_t cpu_freq_hz)
{
    uint32_t cycles_per_us = cpu_freq_hz / 1000000U;
    return cycles_per_us ? cycles / cycles_per_us : 0;
}

static bool update_max(uint32_t *maximum, uint32_t value)
{
    uint32_t current = __atomic_load_n(maximum, __ATOMIC_RELAXED);
    while (value > current &&
           !__atomic_compare_exchange_n(maximum, &current, value, false,
                                        __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
    }
    return value > current;
}

static void calc_rbj_biquad(const peq_band_t *b, uint32_t fs, float coef[5])
{
    // Default passthrough
    coef[0] = 1.0f; coef[1] = 0.0f; coef[2] = 0.0f; coef[3] = 0.0f; coef[4] = 0.0f;

    if (!b->enabled || fs == 0) {
        return;
    }

    float freq = clampf(b->freq, 15.0f, (float)fs * 0.45f);
    float q = clampf(b->q, 0.2f, 15.0f);
    float gain_db = clampf(b->gain_db, -15.0f, 15.0f);

    if ((b->type == PEQ_PEAKING || b->type == PEQ_LOW_SHELF || b->type == PEQ_HIGH_SHELF) && fabsf(gain_db) < 0.05f) {
        return;
    }

    double A = pow(10.0, (double)gain_db / 40.0);
    double w0 = 2.0 * M_PI * (double)freq / (double)fs;
    double cos_w0 = cos(w0);
    double sin_w0 = sin(w0);
    double alpha = sin_w0 / (2.0 * (double)q);

    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a0 = 1.0, a1 = 0.0, a2 = 0.0;

    switch (b->type) {
    case PEQ_PEAKING:
        b0 = 1.0 + alpha * A;
        b1 = -2.0 * cos_w0;
        b2 = 1.0 - alpha * A;
        a0 = 1.0 + alpha / A;
        a1 = -2.0 * cos_w0;
        a2 = 1.0 - alpha / A;
        break;
    case PEQ_LOW_SHELF: {
        double sq = 2.0 * sqrt(A) * alpha;
        b0 = A * ((A + 1.0) - (A - 1.0) * cos_w0 + sq);
        b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cos_w0);
        b2 = A * ((A + 1.0) - (A - 1.0) * cos_w0 - sq);
        a0 = (A + 1.0) + (A - 1.0) * cos_w0 + sq;
        a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cos_w0);
        a2 = (A + 1.0) + (A - 1.0) * cos_w0 - sq;
        break;
    }
    case PEQ_HIGH_SHELF: {
        double sq = 2.0 * sqrt(A) * alpha;
        b0 = A * ((A + 1.0) + (A - 1.0) * cos_w0 + sq);
        b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cos_w0);
        b2 = A * ((A + 1.0) + (A - 1.0) * cos_w0 - sq);
        a0 = (A + 1.0) - (A - 1.0) * cos_w0 + sq;
        a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cos_w0);
        a2 = (A + 1.0) - (A - 1.0) * cos_w0 - sq;
        break;
    }
    case PEQ_LOW_PASS:
        b0 = (1.0 - cos_w0) * 0.5;
        b1 = 1.0 - cos_w0;
        b2 = (1.0 - cos_w0) * 0.5;
        a0 = 1.0 + alpha;
        a1 = -2.0 * cos_w0;
        a2 = 1.0 - alpha;
        break;
    case PEQ_HIGH_PASS:
        b0 = (1.0 + cos_w0) * 0.5;
        b1 = -(1.0 + cos_w0);
        b2 = (1.0 + cos_w0) * 0.5;
        a0 = 1.0 + alpha;
        a1 = -2.0 * cos_w0;
        a2 = 1.0 - alpha;
        break;
    default:
        return;
    }

    coef[0] = (float)(b0 / a0);
    coef[1] = (float)(b1 / a0);
    coef[2] = (float)(b2 / a0);
    coef[3] = (float)(a1 / a0);
    coef[4] = (float)(a2 / a0);
}

static void rebuild_runtime_coeffs(uint32_t fs, bool clear_state,
                                   const dsp_preset_t *config)
{
    preamp_linear = powf(10.0f, clampf(config->preamp_db, -18.0f, 6.0f) / 20.0f);
    active_stage = config->stage;
    active_stage.width = clampf(active_stage.width, 0.0f, 1.6f);
    active_stage.crossfeed = clampf(active_stage.crossfeed, 0.0f, 0.6f);

    // 1st-order LPF coefficient for 700 Hz crossfeed
    float fc = 700.0f;
    cf_lp_a = expf(-2.0f * (float)M_PI * fc / (float)fs);

    for (int i = 0; i < PEQ_MAX_BANDS; i++) {
        calc_rbj_biquad(&config->bands[i], fs, biquad_coeffs[i]);
        band_active[i] = config->bands[i].enabled &&
                         !((config->bands[i].type <= PEQ_HIGH_SHELF) && fabsf(config->bands[i].gain_db) < 0.05f);
        if (clear_state) {
            biquad_w_l[i][0] = 0.0f;
            biquad_w_l[i][1] = 0.0f;
            biquad_w_r[i][0] = 0.0f;
            biquad_w_r[i][1] = 0.0f;
        }
    }

    if (clear_state) {
        cf_lp_l = 0.0f;
        cf_lp_r = 0.0f;
    }
}

void dsp_engine_init(uint32_t sample_rate)
{
    memset(&pending_cfg, 0, sizeof(pending_cfg));
    snprintf(pending_cfg.name, sizeof(pending_cfg.name), "Flat");
    static const float def_freqs[PEQ_MAX_BANDS] = {
        25, 40, 63, 100, 160, 250, 400, 630, 1000, 1600, 2500, 4000, 6300, 10000, 16000
    };
    for (int i = 0; i < PEQ_MAX_BANDS; i++) {
        pending_cfg.bands[i].type = PEQ_PEAKING;
        pending_cfg.bands[i].freq = def_freqs[i];
        pending_cfg.bands[i].gain_db = 0.0f;
        pending_cfg.bands[i].q = 1.41f;
        pending_cfg.bands[i].enabled = true;
    }
    pending_cfg.stage.enabled = false;
    pending_cfg.stage.width = 1.0f;
    pending_cfg.stage.crossfeed = 0.0f;

    portENTER_CRITICAL(&pending_cfg_mux);
    active_sample_rate = sample_rate;
    sr_dirty = false;
    pending_cfg_version = 1;
    applied_cfg_version = 1;
    portEXIT_CRITICAL(&pending_cfg_mux);
    rebuild_runtime_coeffs(sample_rate, true, &pending_cfg);
    ESP_LOGI(TAG, "DSP Engine initialized @ %lu Hz (15-band PEQ + Soundstage)", (unsigned long)sample_rate);
}

void dsp_engine_set_sample_rate(uint32_t sample_rate)
{
    portENTER_CRITICAL(&pending_cfg_mux);
    active_sample_rate = sample_rate;
    sr_dirty = true;
    portEXIT_CRITICAL(&pending_cfg_mux);
}

void dsp_engine_apply_preset(const dsp_preset_t *preset)
{
    if (!preset) return;
    portENTER_CRITICAL(&pending_cfg_mux);
    memcpy(&pending_cfg, preset, sizeof(dsp_preset_t));
    pending_cfg_version++;
    portEXIT_CRITICAL(&pending_cfg_mux);
}

void dsp_engine_get_preset(dsp_preset_t *out_preset)
{
    if (!out_preset) return;
    portENTER_CRITICAL(&pending_cfg_mux);
    memcpy(out_preset, &pending_cfg, sizeof(dsp_preset_t));
    portEXIT_CRITICAL(&pending_cfg_mux);
}

void dsp_engine_set_band(uint8_t band_idx, const peq_band_t *band)
{
    if (band_idx >= PEQ_MAX_BANDS || !band) return;
    portENTER_CRITICAL(&pending_cfg_mux);
    pending_cfg.bands[band_idx] = *band;
    pending_cfg_version++;
    portEXIT_CRITICAL(&pending_cfg_mux);
}

void dsp_engine_set_preamp(float preamp_db)
{
    portENTER_CRITICAL(&pending_cfg_mux);
    pending_cfg.preamp_db = clampf(preamp_db, -18.0f, 6.0f);
    pending_cfg_version++;
    portEXIT_CRITICAL(&pending_cfg_mux);
}

void dsp_engine_set_stage(const soundstage_cfg_t *stage)
{
    if (!stage) return;
    portENTER_CRITICAL(&pending_cfg_mux);
    pending_cfg.stage = *stage;
    pending_cfg_version++;
    portEXIT_CRITICAL(&pending_cfg_mux);
}

void dsp_engine_get_timing(dsp_engine_timing_t *timing, bool reset_max)
{
    if (!timing) return;

    timing->dsp_avg_us =
        __atomic_load_n(&dsp_avg_us_x16, __ATOMIC_RELAXED) >> 4;
    timing->dsp_max_us = reset_max
        ? __atomic_exchange_n(&dsp_max_us, 0, __ATOMIC_RELAXED)
        : __atomic_load_n(&dsp_max_us, __ATOMIC_RELAXED);
    timing->dsp_budget_us =
        __atomic_load_n(&dsp_last_budget_us, __ATOMIC_RELAXED);
    timing->rebuild_max_us = reset_max
        ? __atomic_exchange_n(&dsp_rebuild_max_us, 0, __ATOMIC_RELAXED)
        : __atomic_load_n(&dsp_rebuild_max_us, __ATOMIC_RELAXED);
    timing->last_frames = __atomic_load_n(&dsp_last_frames, __ATOMIC_RELAXED);
    timing->rebuild_count = __atomic_load_n(&dsp_rebuild_count, __ATOMIC_RELAXED);
    timing->load_max_permille = reset_max
        ? __atomic_exchange_n(&dsp_load_max_permille, 0, __ATOMIC_RELAXED)
        : __atomic_load_n(&dsp_load_max_permille, __ATOMIC_RELAXED);
    timing->frames_max = reset_max
        ? __atomic_exchange_n(&dsp_frames_max, 0, __ATOMIC_RELAXED)
        : __atomic_load_n(&dsp_frames_max, __ATOMIC_RELAXED);
}

void dsp_engine_set_channel_gains(float left_gain, float right_gain)
{
    left_gain = clampf(left_gain, 0.0f, 1.0f);
    right_gain = clampf(right_gain, 0.0f, 1.0f);

    portENTER_CRITICAL(&output_gain_mux);
    output_gain_l = left_gain;
    output_gain_r = right_gain;
    portEXIT_CRITICAL(&output_gain_mux);
}

static inline float soft_limit(float x)
{
    // Smooth knee limiter above 0.92f to prevent harsh digital clipping
    const float thresh = 0.92f;
    float ax = fabsf(x);
    if (ax <= thresh) {
        return x;
    }
    float sign = (x >= 0.0f) ? 1.0f : -1.0f;
    float excess = ax - thresh;
    return sign * (thresh + (1.0f - thresh) * tanhf(excess / (1.0f - thresh)));
}

void dsp_engine_process_i32(int32_t *interleaved_lr, size_t num_frames)
{
    uint32_t dsp_start_cycles = esp_cpu_get_cycle_count();
    uint32_t cpu_freq_hz = (uint32_t)esp_clk_cpu_freq();
    uint32_t sample_rate;
    bool sample_rate_changed;
    dsp_preset_t config_snapshot;
    uint32_t config_version;
    bool config_changed;
    portENTER_CRITICAL(&pending_cfg_mux);
    sample_rate = active_sample_rate;
    sample_rate_changed = sr_dirty;
    if (sample_rate_changed) {
        sr_dirty = false;
    }
    config_version = pending_cfg_version;
    config_changed = config_version != applied_cfg_version;
    if (sample_rate_changed || config_changed) {
        memcpy(&config_snapshot, &pending_cfg, sizeof(config_snapshot));
    }
    portEXIT_CRITICAL(&pending_cfg_mux);

    uint32_t rebuild_elapsed_us = 0;
    bool rebuild_occurred = false;
    if (sample_rate_changed) {
        uint32_t rebuild_start_cycles = esp_cpu_get_cycle_count();
        rebuild_runtime_coeffs(sample_rate, true, &config_snapshot);
        rebuild_elapsed_us = cycles_to_us(
            esp_cpu_get_cycle_count() - rebuild_start_cycles, cpu_freq_hz);
        rebuild_occurred = true;
        applied_cfg_version = config_version;
    } else if (config_changed) {
        uint32_t rebuild_start_cycles = esp_cpu_get_cycle_count();
        rebuild_runtime_coeffs(sample_rate, false, &config_snapshot);
        rebuild_elapsed_us = cycles_to_us(
            esp_cpu_get_cycle_count() - rebuild_start_cycles, cpu_freq_hz);
        rebuild_occurred = true;
        applied_cfg_version = config_version;
    }
    if (rebuild_occurred) {
        update_max(&dsp_rebuild_max_us, rebuild_elapsed_us);
        __atomic_fetch_add(&dsp_rebuild_count, 1, __ATOMIC_RELAXED);
    }

    const float inv_scale = 1.0f / 2147483648.0f;
    const float out_scale = 2147483647.0f;
    const float pre = preamp_linear;
    float gain_l;
    float gain_r;
    portENTER_CRITICAL(&output_gain_mux);
    gain_l = output_gain_l;
    gain_r = output_gain_r;
    portEXIT_CRITICAL(&output_gain_mux);

    size_t offset = 0;
    while (offset < num_frames) {
        size_t blk = num_frames - offset;
        if (blk > DSP_MAX_BLOCK_FRAMES) {
            blk = DSP_MAX_BLOCK_FRAMES;
        }

        int32_t *p = &interleaved_lr[offset * 2];

        // 1. De-interleave + Preamp
        for (size_t i = 0; i < blk; i++) {
            buf_l[i] = (float)p[i * 2] * inv_scale * pre;
            buf_r[i] = (float)p[i * 2 + 1] * inv_scale * pre;
        }

        // 2. 15-Band PEQ (ESP32-S3 SIMD accelerated via esp-dsp)
        for (int b = 0; b < PEQ_MAX_BANDS; b++) {
            if (band_active[b]) {
                dsps_biquad_f32(buf_l, buf_l, (int)blk, biquad_coeffs[b], biquad_w_l[b]);
                dsps_biquad_f32(buf_r, buf_r, (int)blk, biquad_coeffs[b], biquad_w_r[b]);
            }
        }

        // 3. Soundstage Enhancer (Mid/Side Stereo Width + Bauer Crossfeed)
        if (active_stage.enabled) {
            const float w = active_stage.width;
            const float cf = active_stage.crossfeed;
            const float a = cf_lp_a;
            const float b_lp = 1.0f - a;
            const float direct = 1.0f - (cf * 0.35f);

            for (size_t i = 0; i < blk; i++) {
                float l = buf_l[i];
                float r = buf_r[i];

                // Mid/Side width adjustment
                float mid = 0.5f * (l + r);
                float side = 0.5f * (l - r) * w;
                l = mid + side;
                r = mid - side;

                // Headphone crossfeed (1st-order LPF cross-mix)
                if (cf > 0.001f) {
                    cf_lp_l = a * cf_lp_l + b_lp * l;
                    cf_lp_r = a * cf_lp_r + b_lp * r;
                    buf_l[i] = l * direct + cf_lp_r * cf;
                    buf_r[i] = r * direct + cf_lp_l * cf;
                } else {
                    buf_l[i] = l;
                    buf_r[i] = r;
                }
            }
        }

        // 4. Per-channel Output Volume + Soft Limiter + Interleave to 32-bit I2S
        for (size_t i = 0; i < blk; i++) {
            float l = soft_limit(buf_l[i] * gain_l);
            float r = soft_limit(buf_r[i] * gain_r);
            p[i * 2] = (int32_t)(l * out_scale);
            p[i * 2 + 1] = (int32_t)(r * out_scale);
        }

        offset += blk;
    }

    // This cycle-counter interval is wall time, including interrupts and critical sections;
    // dsp_max_us is therefore an upper bound on DSP execution time.
    uint32_t elapsed_us = cycles_to_us(
        esp_cpu_get_cycle_count() - dsp_start_cycles, cpu_freq_hz);
    uint32_t elapsed_us_x16 = elapsed_us << 4;
    uint32_t avg_us_x16 = __atomic_load_n(&dsp_avg_us_x16, __ATOMIC_RELAXED);
    if (dsp_timing_initialized == 0) {
        avg_us_x16 = elapsed_us_x16;
        dsp_timing_initialized = 1;
    } else if (elapsed_us_x16 > avg_us_x16) {
        avg_us_x16 += (elapsed_us_x16 - avg_us_x16) / 8;
    } else {
        avg_us_x16 -= (avg_us_x16 - elapsed_us_x16) / 8;
    }
    uint32_t last_frames = (uint32_t)num_frames;
    uint32_t budget_us = sample_rate
        ? (uint32_t)(((uint64_t)last_frames * 1000000U) / sample_rate)
        : 0;
    uint32_t load_permille = 0;
    if (budget_us != 0) {
        uint64_t load = ((uint64_t)elapsed_us * 1000U) / budget_us;
        load_permille = load > UINT32_MAX ? UINT32_MAX : (uint32_t)load;
    }

    __atomic_store_n(&dsp_avg_us_x16, avg_us_x16, __ATOMIC_RELAXED);
    if (update_max(&dsp_max_us, elapsed_us)) {
        __atomic_store_n(&dsp_frames_max, last_frames, __ATOMIC_RELAXED);
    }
    update_max(&dsp_load_max_permille, load_permille);
    __atomic_store_n(&dsp_last_frames, last_frames, __ATOMIC_RELAXED);
    __atomic_store_n(&dsp_last_budget_us, budget_us, __ATOMIC_RELAXED);
}
