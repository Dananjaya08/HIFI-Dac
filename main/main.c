#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#include "esp_private/usb_phy.h"
#include "nvs_flash.h"
#include "tusb.h"
#include "portable/synopsys/dwc2/dcd_dwc2_diag.h"
#include "usb_descriptors.h"
#include "i2s_audio.h"
#include "dsp_engine.h"
#include "preset_nvs.h"
#if !CONFIG_USB_DAC_UAC_ONLY
#include "cdc_protocol.h"
#endif
#include "oled_ui.h"

static const char *TAG = "usb_dac";

// Supported sample rates (UAC2)
static const uint32_t sample_rates[] = {44100, 48000, 88200};
#define N_SAMPLE_RATES TU_ARRAY_SIZE(sample_rates)

static uint32_t current_sample_rate = 48000;
static bool rate_changed = false;
static portMUX_TYPE sample_rate_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool audio_streaming = false;

typedef struct {
    uint32_t rx_bytes_total;
    uint32_t rx_packets_total;
    uint32_t sample_rate_switches;
    uint32_t feature_volume_sets;
    uint32_t feature_mute_sets;
    uint16_t fifo_min;
    uint16_t fifo_max;
    uint32_t underruns;
    uint32_t i2s_write_errors;
    uint32_t i2s_write_timeouts;
    uint32_t i2s_short_writes;
    uint32_t dsp_blocks;
    uint64_t dsp_total_us;
    uint32_t dsp_max_us;
    uint32_t dsp_max_block_us;
    uint32_t max_read_gap_us;
    uint32_t read_stalls_over_4ms;
    uint32_t i2s_frames_written;
    int32_t i2s_lead_min_frames;
    int32_t i2s_lead_max_frames;
    int64_t i2s_lead_sum_frames;
    uint32_t i2s_lead_samples;
    uint32_t i2s_lead_nonpositive;
    int32_t i2s_first_lead_frames;
    uint32_t i2s_first_lead_rate;
    bool i2s_first_lead_valid;
    bool stream_start_log_pending;
    int64_t stream_started_at_us;
} audio_diag_t;

static portMUX_TYPE audio_diag_mux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t audio_status_task_handle = NULL;
static uint8_t audio_alt_setting = 0;
static audio_diag_t audio_diag = {
    .fifo_min = UINT16_MAX,
    .i2s_lead_min_frames = INT32_MAX,
    .i2s_lead_max_frames = INT32_MIN,
};

// Audio controls (Master + L + R)
static int8_t mute[CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX + 1] = {0};
static int16_t volume[CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX + 1] = {0};

static usb_phy_handle_t phy_hdl = NULL;

static void reset_i2s_lead_metrics(bool new_stream_epoch)
{
    portENTER_CRITICAL(&audio_diag_mux);
    i2s_audio_reset_completed_dma_buffers();
    audio_diag.i2s_frames_written = 0;
    audio_diag.i2s_lead_min_frames = INT32_MAX;
    audio_diag.i2s_lead_max_frames = INT32_MIN;
    audio_diag.i2s_lead_sum_frames = 0;
    audio_diag.i2s_lead_samples = 0;
    audio_diag.i2s_lead_nonpositive = 0;
    if (new_stream_epoch) {
        audio_diag.i2s_first_lead_frames = 0;
        audio_diag.i2s_first_lead_rate = 0;
        audio_diag.i2s_first_lead_valid = false;
        audio_diag.stream_start_log_pending = false;
        audio_diag.stream_started_at_us =
            audio_streaming ? esp_timer_get_time() : 0;
    }
    portEXIT_CRITICAL(&audio_diag_mux);
}

static void set_audio_alt_setting(uint8_t alt)
{
    if (audio_alt_setting != alt) {
        audio_alt_setting = alt;
        audio_streaming = alt != 0;
        reset_i2s_lead_metrics(true);
    }
}

static uint32_t sample_rate_snapshot(void)
{
    portENTER_CRITICAL(&sample_rate_mux);
    uint32_t sample_rate = current_sample_rate;
    portEXIT_CRITICAL(&sample_rate_mux);
    return sample_rate;
}

static void set_sample_rate(uint32_t sample_rate)
{
    portENTER_CRITICAL(&sample_rate_mux);
    if (sample_rate != current_sample_rate) {
        current_sample_rate = sample_rate;
        rate_changed = true;
    }
    portEXIT_CRITICAL(&sample_rate_mux);
}

static bool take_sample_rate_change(uint32_t *sample_rate)
{
    bool changed;
    portENTER_CRITICAL(&sample_rate_mux);
    changed = rate_changed;
    if (changed) {
        *sample_rate = current_sample_rate;
        rate_changed = false;
    }
    portEXIT_CRITICAL(&sample_rate_mux);
    return changed;
}

static void retry_sample_rate_change(void)
{
    portENTER_CRITICAL(&sample_rate_mux);
    rate_changed = true;
    portEXIT_CRITICAL(&sample_rate_mux);
}

static int32_t effective_channel_volume_q8(uint8_t channel)
{
    int32_t db_q8 = (int32_t)volume[0] + (int32_t)volume[channel];
    if (db_q8 <= -90 * 256) return -90 * 256;
    if (db_q8 >= 0) return 0;
    return db_q8;
}

static float effective_channel_gain(uint8_t channel)
{
    int32_t db_q8 = effective_channel_volume_q8(channel);
    if (mute[0] || mute[channel] || db_q8 <= -90 * 256) return 0.0f;
    return powf(10.0f, (float)db_q8 / (256.0f * 20.0f));
}

static void update_channel_gains(void)
{
    dsp_engine_set_channel_gains(effective_channel_gain(1), effective_channel_gain(2));
}

static float effective_volume_db(void)
{
    int32_t left_db_q8 = effective_channel_volume_q8(1);
    int32_t right_db_q8 = effective_channel_volume_q8(2);
    return (float)(left_db_q8 + right_db_q8) / (2.0f * 256.0f);
}

static int effective_mute(void)
{
    return mute[0] || (mute[1] && mute[2]);
}

bool tud_audio_rx_done_isr(uint8_t rhport, uint16_t n_bytes_received,
                           uint8_t func_id, uint8_t ep_out, uint8_t cur_alt_setting)
{
    (void)rhport;
    (void)func_id;
    (void)ep_out;
    (void)cur_alt_setting;
    portENTER_CRITICAL_ISR(&audio_diag_mux);
    audio_diag.rx_packets_total++;
    audio_diag.rx_bytes_total += n_bytes_received;
    portEXIT_CRITICAL_ISR(&audio_diag_mux);
    return true;
}

//--------------------------------------------------------------------+
// USB PHY Init (ESP32-S3 Internal OTG PHY)
//--------------------------------------------------------------------+
static void usb_phy_init_device(void)
{
    usb_phy_config_t phy_conf = {
        .controller = USB_PHY_CTRL_OTG,
        .target = USB_PHY_TARGET_INT,
        .otg_mode = USB_OTG_MODE_DEVICE,
        .otg_speed = USB_PHY_SPEED_FULL,
    };
    ESP_ERROR_CHECK(usb_new_phy(&phy_conf, &phy_hdl));
}

//--------------------------------------------------------------------+
// TinyUSB Audio Callbacks
//--------------------------------------------------------------------+
static bool tud_audio_clock_get_request(uint8_t rhport, audio_control_request_t const *request)
{
    TU_ASSERT(request->bEntityID == UAC2_ENTITY_CLOCK);
    if (request->bControlSelector == AUDIO_CS_CTRL_SAM_FREQ) {
        if (request->bRequest == AUDIO_CS_REQ_CUR) {
            audio_control_cur_4_t curf = {(int32_t)tu_htole32(sample_rate_snapshot())};
            return tud_audio_buffer_and_schedule_control_xfer(rhport, (tusb_control_request_t const *)request, &curf, sizeof(curf));
        } else if (request->bRequest == AUDIO_CS_REQ_RANGE) {
            audio_control_range_4_n_t(N_SAMPLE_RATES) rangef = {
                .wNumSubRanges = tu_htole16(N_SAMPLE_RATES)
            };
            for (uint8_t i = 0; i < N_SAMPLE_RATES; i++) {
                rangef.subrange[i].bMin = (int32_t)sample_rates[i];
                rangef.subrange[i].bMax = (int32_t)sample_rates[i];
                rangef.subrange[i].bRes = 0;
            }
            return tud_audio_buffer_and_schedule_control_xfer(rhport, (tusb_control_request_t const *)request, &rangef, sizeof(rangef));
        }
    } else if (request->bControlSelector == AUDIO_CS_CTRL_CLK_VALID && request->bRequest == AUDIO_CS_REQ_CUR) {
        audio_control_cur_1_t cur_valid = {.bCur = 1};
        return tud_audio_buffer_and_schedule_control_xfer(rhport, (tusb_control_request_t const *)request, &cur_valid, sizeof(cur_valid));
    }
    return false;
}

static bool tud_audio_clock_set_request(uint8_t rhport, audio_control_request_t const *request, uint8_t const *buf)
{
    (void)rhport;
    TU_ASSERT(request->bEntityID == UAC2_ENTITY_CLOCK);
    TU_VERIFY(request->bRequest == AUDIO_CS_REQ_CUR);
    if (request->bControlSelector == AUDIO_CS_CTRL_SAM_FREQ) {
        TU_VERIFY(request->wLength == sizeof(audio_control_cur_4_t));
        uint32_t new_rate = (uint32_t)((audio_control_cur_4_t const *)buf)->bCur;
        uint32_t previous_rate = sample_rate_snapshot();
        ESP_LOGI(TAG, "UAC2 clock SET_CUR: %lu -> %lu Hz",
                 (unsigned long)previous_rate, (unsigned long)new_rate);
        bool supported = false;
        for (uint8_t i = 0; i < N_SAMPLE_RATES; i++) {
            if (new_rate == sample_rates[i]) {
                supported = true;
                break;
            }
        }
        if (!supported) {
            ESP_LOGW(TAG, "Rejecting unsupported sample rate: %lu Hz",
                     (unsigned long)new_rate);
            return false;
        }
        set_sample_rate(new_rate);
        return true;
    }
    return false;
}

static bool tud_audio_feature_unit_get_request(uint8_t rhport, audio_control_request_t const *request)
{
    TU_ASSERT(request->bEntityID == UAC2_ENTITY_FEATURE_UNIT);
    TU_VERIFY(request->bChannelNumber <= CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX);
    if (request->bControlSelector == AUDIO_FU_CTRL_MUTE && request->bRequest == AUDIO_CS_REQ_CUR) {
        audio_control_cur_1_t cur = {.bCur = mute[request->bChannelNumber]};
        return tud_audio_buffer_and_schedule_control_xfer(rhport, (tusb_control_request_t const *)request, &cur, sizeof(cur));
    }
    if (request->bControlSelector == AUDIO_FU_CTRL_VOLUME) {
        if (request->bRequest == AUDIO_CS_REQ_RANGE) {
            audio_control_range_2_n_t(1) range = {
                .wNumSubRanges = tu_htole16(1),
                .subrange[0] = {.bMin = tu_htole16(-90 * 256), .bMax = tu_htole16(0), .bRes = tu_htole16(256)}
            };
            return tud_audio_buffer_and_schedule_control_xfer(rhport, (tusb_control_request_t const *)request, &range, sizeof(range));
        }
        if (request->bRequest == AUDIO_CS_REQ_CUR) {
            audio_control_cur_2_t cur = {.bCur = tu_htole16(volume[request->bChannelNumber])};
            return tud_audio_buffer_and_schedule_control_xfer(rhport, (tusb_control_request_t const *)request, &cur, sizeof(cur));
        }
    }
    return false;
}

static bool tud_audio_feature_unit_set_request(uint8_t rhport, audio_control_request_t const *request, uint8_t const *buf)
{
    (void)rhport;
    TU_ASSERT(request->bEntityID == UAC2_ENTITY_FEATURE_UNIT);
    TU_VERIFY(request->bChannelNumber <= CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX);
    TU_VERIFY(request->bRequest == AUDIO_CS_REQ_CUR);
    if (request->bControlSelector == AUDIO_FU_CTRL_MUTE) {
        TU_VERIFY(request->wLength == sizeof(audio_control_cur_1_t));
        mute[request->bChannelNumber] = ((audio_control_cur_1_t const *)buf)->bCur;
        update_channel_gains();
        portENTER_CRITICAL(&audio_diag_mux);
        audio_diag.feature_mute_sets++;
        portEXIT_CRITICAL(&audio_diag_mux);
        return true;
    }
    if (request->bControlSelector == AUDIO_FU_CTRL_VOLUME) {
        TU_VERIFY(request->wLength == sizeof(audio_control_cur_2_t));
        volume[request->bChannelNumber] = ((audio_control_cur_2_t const *)buf)->bCur;
        update_channel_gains();
        portENTER_CRITICAL(&audio_diag_mux);
        audio_diag.feature_volume_sets++;
        portEXIT_CRITICAL(&audio_diag_mux);
        return true;
    }
    return false;
}

bool tud_audio_get_req_entity_cb(uint8_t rhport, tusb_control_request_t const *p_request)
{
    audio_control_request_t const *request = (audio_control_request_t const *)p_request;
    if (request->bEntityID == UAC2_ENTITY_CLOCK) {
        return tud_audio_clock_get_request(rhport, request);
    }
    if (request->bEntityID == UAC2_ENTITY_FEATURE_UNIT) {
        return tud_audio_feature_unit_get_request(rhport, request);
    }
    return false;
}

bool tud_audio_set_req_entity_cb(uint8_t rhport, tusb_control_request_t const *p_request, uint8_t *buf)
{
    audio_control_request_t const *request = (audio_control_request_t const *)p_request;
    if (request->bEntityID == UAC2_ENTITY_FEATURE_UNIT) {
        return tud_audio_feature_unit_set_request(rhport, request, buf);
    }
    if (request->bEntityID == UAC2_ENTITY_CLOCK) {
        return tud_audio_clock_set_request(rhport, request, buf);
    }
    return false;
}

bool tud_audio_set_itf_close_ep_cb(uint8_t rhport, tusb_control_request_t const *request)
{
    (void)rhport;
    uint8_t itf = tu_u16_low(tu_le16toh(request->wIndex));
    uint8_t alt = tu_u16_low(tu_le16toh(request->wValue));
    if (itf == ITF_NUM_AUDIO_STREAMING && alt == 0) {
        ESP_LOGI(TAG, "UAC2 audio interface closing for alt=%u", alt);
        set_audio_alt_setting(alt);
    }
    return true;
}

bool tud_audio_set_itf_cb(uint8_t rhport, tusb_control_request_t const *request)
{
    (void)rhport;
    uint8_t itf = tu_u16_low(tu_le16toh(request->wIndex));
    uint8_t alt = tu_u16_low(tu_le16toh(request->wValue));
    if (itf == ITF_NUM_AUDIO_STREAMING) {
        ESP_LOGI(TAG, "UAC2 audio interface selected alt=%u", alt);
        set_audio_alt_setting(alt);
    }
    return true;
}

//--------------------------------------------------------------------+
// Core 0: TinyUSB Device Task
//--------------------------------------------------------------------+
static void usb_device_task(void *arg)
{
    (void)arg;
    while (1) {
        tud_task();
    }
}

#if !CONFIG_USB_DAC_UAC_ONLY
static void cdc_write_all(const char *data, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        uint32_t w = tud_cdc_write(data + sent, (uint32_t)(len - sent));
        tud_cdc_write_flush();
        sent += w;
        if (w == 0) {
            vTaskDelay(1);
        }
    }
}

static void cdc_control_task(void *arg)
{
    (void)arg;
    char rx_buf[512];
    size_t rx_pos = 0;

    while (1) {
        while (tud_cdc_available()) {
            uint8_t ch;
            if (tud_cdc_read(&ch, 1) == 1) {
                if (ch == '\n' || ch == '\r') {
                    if (rx_pos > 0) {
                        rx_buf[rx_pos] = '\0';
                        cdc_audio_status_t st = {
                            .sample_rate = sample_rate_snapshot(),
                            .streaming = audio_streaming,
                            .vol_db = effective_volume_db(),
                            .mute = effective_mute(),
                        };
                        char *resp = cdc_protocol_handle_line(rx_buf, &st);
                        if (resp) {
                            cdc_write_all(resp, strlen(resp));
                            cdc_write_all("\n", 1);
                            free(resp);
                        }
                        rx_pos = 0;
                    }
                } else if (rx_pos < sizeof(rx_buf) - 1) {
                    rx_buf[rx_pos++] = (char)ch;
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
#endif

//--------------------------------------------------------------------+
// Core 1: Real-Time Audio & DSP Task
//--------------------------------------------------------------------+
#define AUDIO_READ_BLOCK_SZ (8 * CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX)

static uint8_t usb_audio_buf[AUDIO_READ_BLOCK_SZ];
static int32_t audio_buf[AUDIO_READ_BLOCK_SZ / 3];

static void audio_diag_record_fifo_level(uint16_t level)
{
    portENTER_CRITICAL(&audio_diag_mux);
    if (level < audio_diag.fifo_min) {
        audio_diag.fifo_min = level;
    }
    if (level > audio_diag.fifo_max) {
        audio_diag.fifo_max = level;
    }
    portEXIT_CRITICAL(&audio_diag_mux);
}

static void audio_diag_record_underrun(void)
{
    portENTER_CRITICAL(&audio_diag_mux);
    audio_diag.underruns++;
    portEXIT_CRITICAL(&audio_diag_mux);
}

static audio_diag_t audio_diag_take_interval(void)
{
    audio_diag_t snapshot;
    portENTER_CRITICAL(&audio_diag_mux);
    snapshot = audio_diag;
    audio_diag.fifo_min = UINT16_MAX;
    audio_diag.fifo_max = 0;
    audio_diag.underruns = 0;
    audio_diag.i2s_write_errors = 0;
    audio_diag.i2s_write_timeouts = 0;
    audio_diag.i2s_short_writes = 0;
    audio_diag.dsp_blocks = 0;
    audio_diag.dsp_total_us = 0;
    audio_diag.dsp_max_us = 0;
    audio_diag.dsp_max_block_us = 0;
    audio_diag.max_read_gap_us = 0;
    audio_diag.read_stalls_over_4ms = 0;
    audio_diag.i2s_lead_min_frames = INT32_MAX;
    audio_diag.i2s_lead_max_frames = INT32_MIN;
    audio_diag.i2s_lead_sum_frames = 0;
    audio_diag.i2s_lead_samples = 0;
    audio_diag.i2s_lead_nonpositive = 0;
    portEXIT_CRITICAL(&audio_diag_mux);
    return snapshot;
}

static void audio_diag_record_i2s_write(size_t bytes_written)
{
    bool notify_status_task = false;

    portENTER_CRITICAL(&audio_diag_mux);
    audio_diag.i2s_frames_written += (uint32_t)(bytes_written / 8);
    uint32_t frames_done = i2s_audio_get_completed_dma_frames();
    int32_t lead_frames =
        (int32_t)(audio_diag.i2s_frames_written - frames_done);
    if (lead_frames < audio_diag.i2s_lead_min_frames) {
        audio_diag.i2s_lead_min_frames = lead_frames;
    }
    if (lead_frames > audio_diag.i2s_lead_max_frames) {
        audio_diag.i2s_lead_max_frames = lead_frames;
    }
    audio_diag.i2s_lead_sum_frames += lead_frames;
    audio_diag.i2s_lead_samples++;
    if (lead_frames <= 0) {
        audio_diag.i2s_lead_nonpositive++;
    }
    if (!audio_diag.i2s_first_lead_valid && audio_diag.stream_started_at_us != 0) {
        audio_diag.i2s_first_lead_frames = lead_frames;
        audio_diag.i2s_first_lead_rate = i2s_audio_get_rate();
        audio_diag.i2s_first_lead_valid = true;
        audio_diag.stream_start_log_pending = true;
        notify_status_task = true;
    }
    portEXIT_CRITICAL(&audio_diag_mux);

    if (notify_status_task && audio_status_task_handle) {
        xTaskNotifyGive(audio_status_task_handle);
    }
}

static bool audio_diag_take_stream_start(int32_t *lead_frames, uint32_t *sample_rate)
{
    bool pending;
    portENTER_CRITICAL(&audio_diag_mux);
    pending = audio_diag.stream_start_log_pending;
    if (pending) {
        *lead_frames = audio_diag.i2s_first_lead_frames;
        *sample_rate = audio_diag.i2s_first_lead_rate;
        audio_diag.stream_start_log_pending = false;
    }
    portEXIT_CRITICAL(&audio_diag_mux);
    return pending;
}

static void audio_dsp_task(void *arg)
{
    (void)arg;
    int64_t last_audio_read_us = 0;
    uint32_t requested_sample_rate;

    while (1) {
        if (take_sample_rate_change(&requested_sample_rate)) {
            uint32_t previous_i2s_rate = i2s_audio_get_rate();
            esp_err_t err = i2s_audio_set_rate(requested_sample_rate);
            if (err == ESP_OK) {
                if (requested_sample_rate != previous_i2s_rate) {
                    portENTER_CRITICAL(&audio_diag_mux);
                    audio_diag.sample_rate_switches++;
                    portEXIT_CRITICAL(&audio_diag_mux);
                    reset_i2s_lead_metrics(false);
                }
                dsp_engine_set_sample_rate(requested_sample_rate);
                ESP_LOGI(TAG, "Applied sample rate: %lu Hz",
                         (unsigned long)requested_sample_rate);
            } else {
                ESP_LOGE(TAG, "Sample-rate switch to %lu Hz failed: %s; retrying",
                         (unsigned long)requested_sample_rate, esp_err_to_name(err));
                retry_sample_rate_change();
                vTaskDelay(pdMS_TO_TICKS(100));
            }
        }

        if (!audio_streaming) {
            last_audio_read_us = 0;
        }

        uint16_t avail = tud_audio_available();
        audio_diag_record_fifo_level(avail);

        if (avail >= 6) {
            uint16_t to_read = avail;
            if (to_read > sizeof(usb_audio_buf)) {
                to_read = sizeof(usb_audio_buf);
            }
            to_read -= to_read % 6;

            uint16_t bytes_read = tud_audio_read(usb_audio_buf, to_read);
            if (bytes_read > 0) {
                int64_t read_time_us = esp_timer_get_time();
                if (last_audio_read_us != 0) {
                    uint32_t read_gap_us = (uint32_t)(read_time_us - last_audio_read_us);
                    portENTER_CRITICAL(&audio_diag_mux);
                    if (read_gap_us > audio_diag.max_read_gap_us) {
                        audio_diag.max_read_gap_us = read_gap_us;
                    }
                    if (read_gap_us > 4000) {
                        audio_diag.read_stalls_over_4ms++;
                    }
                    portEXIT_CRITICAL(&audio_diag_mux);
                }
                last_audio_read_us = read_time_us;

                size_t num_frames = bytes_read / 6;
                for (size_t i = 0; i < num_frames * 2; i++) {
                    const uint8_t *p = &usb_audio_buf[i * 3];
                    audio_buf[i] = (int32_t)(((uint32_t)p[0] << 8) |
                                             ((uint32_t)p[1] << 16) |
                                             ((uint32_t)p[2] << 24));
                }
                uint32_t i2s_rate = i2s_audio_get_rate();
                uint32_t block_budget_us = i2s_rate
                    ? (uint32_t)(((uint64_t)num_frames * 1000000) / i2s_rate)
                    : 0;
                int64_t dsp_start_us = esp_timer_get_time();
                dsp_engine_process_i32(audio_buf, num_frames);
                uint32_t dsp_elapsed_us =
                    (uint32_t)(esp_timer_get_time() - dsp_start_us);
                portENTER_CRITICAL(&audio_diag_mux);
                audio_diag.dsp_blocks++;
                audio_diag.dsp_total_us += dsp_elapsed_us;
                if (dsp_elapsed_us > audio_diag.dsp_max_us) {
                    audio_diag.dsp_max_us = dsp_elapsed_us;
                    audio_diag.dsp_max_block_us = block_budget_us;
                }
                portEXIT_CRITICAL(&audio_diag_mux);

                size_t written = 0;
                size_t bytes_to_write = num_frames * 2 * sizeof(audio_buf[0]);
                esp_err_t write_err =
                    i2s_audio_write(audio_buf, bytes_to_write, &written, 20);
                portENTER_CRITICAL(&audio_diag_mux);
                if (write_err != ESP_OK) {
                    audio_diag.i2s_write_errors++;
                    if (write_err == ESP_ERR_TIMEOUT) {
                        audio_diag.i2s_write_timeouts++;
                    }
                }
                if (written < bytes_to_write) {
                    audio_diag.i2s_short_writes++;
                }
                portEXIT_CRITICAL(&audio_diag_mux);
                if (audio_streaming && written > 0) {
                    audio_diag_record_i2s_write(written);
                }
            } else if (audio_streaming) {
                audio_diag_record_underrun();
            }
        } else {
            vTaskDelay(1);
        }
    }
}

static void audio_status_task(void *arg)
{
    (void)arg;
    TickType_t next_status_tick =
        xTaskGetTickCount() + pdMS_TO_TICKS(5000);
    uint32_t last_rx_bytes = 0;
    uint32_t last_volume_sets = 0;
    uint32_t last_mute_sets = 0;
    bool grxfsiz_logged = false;

    while (1) {
        TickType_t now = xTaskGetTickCount();
        int32_t ticks_until_status = (int32_t)(next_status_tick - now);
        if (ticks_until_status > 0) {
            ulTaskNotifyTake(pdTRUE, (TickType_t)ticks_until_status);
        }

        int32_t stream_start_lead_frames;
        uint32_t stream_start_rate;
        if (audio_diag_take_stream_start(&stream_start_lead_frames,
                                         &stream_start_rate)) {
            float lead0_ms = stream_start_rate
                ? (float)stream_start_lead_frames * 1000.0f / stream_start_rate
                : 0.0f;
            ESP_LOGI(TAG, "STREAM START lead0=%+.2fms", lead0_ms);
        }

        now = xTaskGetTickCount();
        if ((int32_t)(now - next_status_tick) < 0) {
            continue;
        }
        next_status_tick += pdMS_TO_TICKS(5000);

        if (tud_mounted()) {
            if (!grxfsiz_logged) {
                tu_fifo_t *audio_fifo = tud_audio_get_ep_out_ff();
                bool fifo_is_internal = audio_fifo && esp_ptr_internal(audio_fifo->buffer);
                ESP_LOGI(TAG, "USB configured: GRXFSIZ=%lu words audio_fifo_internal=%d",
                         (unsigned long)dcd_dwc2_diag_rx_fifo_words(0),
                         fifo_is_internal);
                grxfsiz_logged = true;
            }
        } else {
            grxfsiz_logged = false;
        }

        audio_diag_t snapshot = audio_diag_take_interval();
        uint32_t fifo_overruns = tud_audio_n_take_rx_fifo_overruns(0);
        uint32_t iso_out_drops = dcd_dwc2_diag_take_iso_out_drops();
        uint32_t incomplete_periodic_out =
            dcd_dwc2_diag_take_incomplete_periodic_out();
        uint32_t dsp_average_us = snapshot.dsp_blocks
            ? (uint32_t)(snapshot.dsp_total_us / snapshot.dsp_blocks)
            : 0;
        uint32_t dsp_max_block_us = snapshot.dsp_max_block_us;
        uint32_t fifo_min = snapshot.fifo_min == UINT16_MAX ? 0 : snapshot.fifo_min;
        uint32_t lead_rate = i2s_audio_get_rate();
        float lead_min_ms = snapshot.i2s_lead_samples && lead_rate
            ? (float)snapshot.i2s_lead_min_frames * 1000.0f / lead_rate : 0.0f;
        float lead_max_ms = snapshot.i2s_lead_samples && lead_rate
            ? (float)snapshot.i2s_lead_max_frames * 1000.0f / lead_rate : 0.0f;
        float lead_avg_ms = snapshot.i2s_lead_samples && lead_rate
            ? (float)snapshot.i2s_lead_sum_frames * 1000.0f /
                ((float)snapshot.i2s_lead_samples * lead_rate) : 0.0f;
        float lead0_ms = snapshot.i2s_first_lead_valid &&
                snapshot.i2s_first_lead_rate
            ? (float)snapshot.i2s_first_lead_frames * 1000.0f /
                snapshot.i2s_first_lead_rate : 0.0f;
        float stream_seconds = audio_streaming && snapshot.stream_started_at_us
            ? (float)(esp_timer_get_time() - snapshot.stream_started_at_us) /
                1000000.0f : 0.0f;

        ESP_LOGI(TAG,
                 "Audio status: stream=%d host_sr=%lu i2s_sr=%lu sr_switches=%lu "
                 "rx_packets=%lu rx_delta=%luB/5s fifo=%lu..%lu/%uB "
                 "underrun=%lu fifo_overrun=%lu i2s_err=%lu i2s_timeout=%lu "
                 "i2s_short=%lu dsp_avg/max=%lu/%luus dsp_max_block=%luus "
                 "fu_SET_CUR(vol/mute)=%lu/%lu read_gap_max=%luus read_stall_gt4ms=%lu "
                 "iso_out_drop=%lu iso_incomplete=%lu "
                 "lead_ms=%+.2f/%+.2f/%+.2f lead_nonpos=%lu stream_s=%.1f "
                 "lead0_valid=%d lead0_ms=%+.2f",
                 audio_streaming,
                 (unsigned long)sample_rate_snapshot(),
                 (unsigned long)i2s_audio_get_rate(),
                 (unsigned long)snapshot.sample_rate_switches,
                 (unsigned long)snapshot.rx_packets_total,
                 (unsigned long)(snapshot.rx_bytes_total - last_rx_bytes),
                 (unsigned long)fifo_min,
                 (unsigned long)snapshot.fifo_max,
                 (unsigned)CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ,
                 (unsigned long)snapshot.underruns,
                 (unsigned long)fifo_overruns,
                 (unsigned long)snapshot.i2s_write_errors,
                 (unsigned long)snapshot.i2s_write_timeouts,
                 (unsigned long)snapshot.i2s_short_writes,
                 (unsigned long)dsp_average_us,
                 (unsigned long)snapshot.dsp_max_us,
                 (unsigned long)dsp_max_block_us,
                 (unsigned long)(snapshot.feature_volume_sets - last_volume_sets),
                 (unsigned long)(snapshot.feature_mute_sets - last_mute_sets),
                 (unsigned long)snapshot.max_read_gap_us,
                 (unsigned long)snapshot.read_stalls_over_4ms,
                 (unsigned long)iso_out_drops,
                 (unsigned long)incomplete_periodic_out,
                 lead_min_ms,
                 lead_max_ms,
                 lead_avg_ms,
                 (unsigned long)snapshot.i2s_lead_nonpositive,
                 stream_seconds,
                 snapshot.i2s_first_lead_valid,
                 lead0_ms);

        last_rx_bytes = snapshot.rx_bytes_total;
        last_volume_sets = snapshot.feature_volume_sets;
        last_mute_sets = snapshot.feature_mute_sets;
    }
}

static uint32_t ui_get_sr(void) { return sample_rate_snapshot(); }
static bool ui_is_streaming(void) { return audio_streaming; }
static float ui_get_vol_db(void) { return effective_volume_db(); }
static int ui_get_mute(void) { return effective_mute(); }

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    ESP_LOGI(TAG, "=== ESP32-S3 Hi-Res USB DAC + DSP (UAC2) ===");

    dsp_engine_init(sample_rate_snapshot());
    ESP_ERROR_CHECK(preset_nvs_init());

    dsp_preset_t active_p;
    if (preset_nvs_load(preset_nvs_get_active_id(), &active_p) == ESP_OK) {
        dsp_engine_apply_preset(&active_p);
        ESP_LOGI(TAG, "Loaded preset %u: %s", preset_nvs_get_active_id(), active_p.name);
    }

    ESP_ERROR_CHECK(i2s_audio_init(sample_rate_snapshot()));
    usb_phy_init_device();

    size_t internal_heap_before_usb =
        heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    tusb_rhport_init_t dev_init = {
        .role = TUSB_ROLE_DEVICE,
        .speed = TUSB_SPEED_FULL,
    };
    if (!tusb_init(BOARD_TUD_RHPORT, &dev_init)) {
        ESP_LOGE(TAG, "TinyUSB init failed!");
        return;
    }

    xTaskCreatePinnedToCore(usb_device_task, "usb_dev", 4096, NULL, 5, NULL, 0);
#if !CONFIG_USB_DAC_UAC_ONLY
    xTaskCreatePinnedToCore(cdc_control_task, "cdc_ctrl", 6144, NULL, 3, NULL, 0);
#endif
    xTaskCreatePinnedToCore(audio_status_task, "audio_status", 4096, NULL, 1,
                            &audio_status_task_handle, 0);
    xTaskCreatePinnedToCore(audio_dsp_task, "audio_dsp", 8192, NULL, configMAX_PRIORITIES - 2, NULL, 1);

    ui_callbacks_t ui_cbs = {
        .get_sample_rate = ui_get_sr,
        .is_streaming = ui_is_streaming,
        .get_vol_db = ui_get_vol_db,
        .get_mute = ui_get_mute,
    };
    oled_ui_start(&ui_cbs);

    size_t internal_heap_after_tasks =
        heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    ESP_LOGI(TAG,
             "Internal SRAM: USB audio FIFO=%uB static DRAM; heap free before USB init=%uB after tasks=%uB",
             (unsigned)CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ,
             (unsigned)internal_heap_before_usb,
             (unsigned)internal_heap_after_tasks);

#if CONFIG_USB_DAC_UAC_ONLY
    ESP_LOGI(TAG, "System ready. Native USB OTG exposes UAC2 only; CDC control is disabled.");
#else
    ESP_LOGI(TAG, "System ready. Connect Native USB OTG (GPIO19/20) to PC/Android.");
#endif
}
