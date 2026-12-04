#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_private/usb_phy.h"
#include "esp_memory_utils.h"
#include "nvs_flash.h"
#include "tusb.h"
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
static const uint32_t sample_rates[] = {44100, 48000};
#define N_SAMPLE_RATES TU_ARRAY_SIZE(sample_rates)

static uint32_t current_sample_rate = 48000;
static bool rate_changed = false;
static portMUX_TYPE sample_rate_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool audio_streaming = false;

typedef struct {
    uint32_t rx_bytes_total;
    uint32_t rx_packets_total;
    uint32_t sof_total;
    uint32_t sof_interval;
    uint32_t iso_out_interval;
    uint32_t iso_packets_since_sof;
    uint32_t empty_sofs_current;
    uint32_t empty_sofs_max;
    uint32_t empty_sofs_max_at_ms;
    uint32_t stream_sof_base;
    int64_t stream_started_at_us;
    bool stream_has_sof;
    uint16_t fifo_min;
    uint16_t fifo_max;
    uint32_t fifo_overrun_estimate;
    uint32_t max_read_gap_us;
    uint64_t frames_written;
    uint32_t completed_buffers_base;
    uint32_t i2s_sample_rate;
    int64_t cushion_min_us;
    uint32_t rate_applied_interval;
    uint32_t rate_failed_interval;
    uint32_t last_failed_rate;
    int32_t last_rate_error;
} audio_diag_t;

static portMUX_TYPE audio_diag_mux = portMUX_INITIALIZER_UNLOCKED;
static audio_diag_t audio_diag = {
    .fifo_min = UINT16_MAX,
    .i2s_sample_rate = 48000,
    .cushion_min_us = INT64_MAX,
};

// Audio controls (Master + L + R)
static int8_t mute[CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX + 1] = {0};
static int16_t volume[CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX + 1] = {0};

static usb_phy_handle_t phy_hdl = NULL;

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

static void audio_diag_record_fifo_level(uint16_t level)
{
    portENTER_CRITICAL(&audio_diag_mux);
    if (audio_streaming) {
        if (level < audio_diag.fifo_min) {
            audio_diag.fifo_min = level;
        }
        if (level > audio_diag.fifo_max) {
            audio_diag.fifo_max = level;
        }
    }
    portEXIT_CRITICAL(&audio_diag_mux);
}

static void audio_diag_sample_i2s_cushion(void)
{
    uint64_t frames_written;
    uint32_t completed_buffers_base;
    uint32_t i2s_sample_rate;
    portENTER_CRITICAL(&audio_diag_mux);
    bool streaming = audio_streaming;
    frames_written = audio_diag.frames_written;
    completed_buffers_base = audio_diag.completed_buffers_base;
    i2s_sample_rate = audio_diag.i2s_sample_rate;
    portEXIT_CRITICAL(&audio_diag_mux);

    if (!streaming || i2s_sample_rate == 0) {
        return;
    }

    uint32_t completed_buffers =
        i2s_audio_get_completed_dma_buffers() - completed_buffers_base;
    int64_t cushion_frames =
        (int64_t)frames_written -
        (int64_t)completed_buffers * I2S_AUDIO_DMA_FRAME_NUM;
    int64_t cushion_us = cushion_frames * 1000000 / i2s_sample_rate;

    portENTER_CRITICAL(&audio_diag_mux);
    if (audio_streaming && cushion_us < audio_diag.cushion_min_us) {
        audio_diag.cushion_min_us = cushion_us;
    }
    portEXIT_CRITICAL(&audio_diag_mux);
}

static void audio_diag_record_i2s_write(size_t bytes_written)
{
    portENTER_CRITICAL(&audio_diag_mux);
    if (audio_streaming) {
        audio_diag.frames_written += bytes_written / 8;
    }
    portEXIT_CRITICAL(&audio_diag_mux);
    audio_diag_sample_i2s_cushion();
}

static void audio_diag_begin_stream(void)
{
    portENTER_CRITICAL(&audio_diag_mux);
    audio_diag.stream_started_at_us = esp_timer_get_time();
    audio_diag.stream_sof_base = audio_diag.sof_total;
    audio_diag.stream_has_sof = false;
    audio_diag.iso_packets_since_sof = 0;
    audio_diag.empty_sofs_current = 0;
    audio_diag.empty_sofs_max = 0;
    audio_diag.empty_sofs_max_at_ms = 0;
    audio_diag.fifo_min = UINT16_MAX;
    audio_diag.fifo_max = 0;
    audio_diag.max_read_gap_us = 0;
    audio_diag.fifo_overrun_estimate = 0;
    audio_diag.frames_written = I2S_AUDIO_DMA_RING_FRAMES;
    audio_diag.completed_buffers_base =
        i2s_audio_get_completed_dma_buffers();
    audio_diag.cushion_min_us =
        (int64_t)I2S_AUDIO_DMA_RING_FRAMES * 1000000 /
        audio_diag.i2s_sample_rate;
    audio_streaming = true;
    portEXIT_CRITICAL(&audio_diag_mux);
}

static void audio_diag_end_stream(void)
{
    portENTER_CRITICAL(&audio_diag_mux);
    audio_streaming = false;
    audio_diag.stream_started_at_us = 0;
    audio_diag.stream_has_sof = false;
    audio_diag.iso_packets_since_sof = 0;
    audio_diag.empty_sofs_current = 0;
    audio_diag.frames_written = 0;
    audio_diag.completed_buffers_base =
        i2s_audio_get_completed_dma_buffers();
    portEXIT_CRITICAL(&audio_diag_mux);
}

bool tud_audio_rx_done_isr(uint8_t rhport, uint16_t n_bytes_received,
                           uint8_t func_id, uint8_t ep_out, uint8_t cur_alt_setting)
{
    (void)rhport;
    (void)func_id;
    (void)ep_out;
    (void)cur_alt_setting;
    uint16_t fifo_level = tud_audio_available();
    portENTER_CRITICAL(&audio_diag_mux);
    audio_diag.rx_packets_total++;
    audio_diag.rx_bytes_total += n_bytes_received;
    if (audio_streaming) {
        audio_diag.iso_out_interval++;
        audio_diag.iso_packets_since_sof++;
        if (fifo_level < audio_diag.fifo_min) {
            audio_diag.fifo_min = fifo_level;
        }
        if (fifo_level > audio_diag.fifo_max) {
            audio_diag.fifo_max = fifo_level;
        }
        if (fifo_level >= CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ) {
            audio_diag.fifo_overrun_estimate++;
        }
    }
    portEXIT_CRITICAL(&audio_diag_mux);
    return true;
}

void tud_sof_cb(uint32_t frame_count)
{
    (void)frame_count;
    portENTER_CRITICAL(&audio_diag_mux);
    audio_diag.sof_total++;
    if (audio_streaming) {
        audio_diag.sof_interval++;
        if (audio_diag.stream_has_sof) {
            if (audio_diag.iso_packets_since_sof == 0) {
                audio_diag.empty_sofs_current++;
                if (audio_diag.empty_sofs_current > audio_diag.empty_sofs_max) {
                    audio_diag.empty_sofs_max = audio_diag.empty_sofs_current;
                    audio_diag.empty_sofs_max_at_ms =
                        audio_diag.sof_total - audio_diag.stream_sof_base;
                }
            } else {
                audio_diag.empty_sofs_current = 0;
            }
        } else {
            audio_diag.stream_has_sof = true;
        }
        audio_diag.iso_packets_since_sof = 0;
    }
    portEXIT_CRITICAL(&audio_diag_mux);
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
        return true;
    }
    if (request->bControlSelector == AUDIO_FU_CTRL_VOLUME) {
        TU_VERIFY(request->wLength == sizeof(audio_control_cur_2_t));
        volume[request->bChannelNumber] = ((audio_control_cur_2_t const *)buf)->bCur;
        update_channel_gains();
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
        if (audio_streaming) {
            audio_diag_end_stream();
        }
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
        if (alt == 0) {
            if (audio_streaming) {
                audio_diag_end_stream();
            }
        } else if (!audio_streaming) {
            audio_diag_begin_stream();
        }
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

static audio_diag_t audio_diag_take_interval(void)
{
    audio_diag_t snapshot;
    portENTER_CRITICAL(&audio_diag_mux);
    snapshot = audio_diag;
    audio_diag.sof_interval = 0;
    audio_diag.iso_out_interval = 0;
    audio_diag.empty_sofs_max = 0;
    audio_diag.empty_sofs_max_at_ms = 0;
    audio_diag.fifo_min = UINT16_MAX;
    audio_diag.fifo_max = 0;
    audio_diag.fifo_overrun_estimate = 0;
    audio_diag.max_read_gap_us = 0;
    audio_diag.cushion_min_us = INT64_MAX;
    audio_diag.rate_applied_interval = 0;
    audio_diag.rate_failed_interval = 0;
    audio_diag.last_failed_rate = 0;
    audio_diag.last_rate_error = 0;
    portEXIT_CRITICAL(&audio_diag_mux);
    return snapshot;
}

static void audio_dsp_task(void *arg)
{
    (void)arg;
    int64_t last_audio_read_us = 0;
    uint32_t requested_sample_rate;

    while (1) {
        if (take_sample_rate_change(&requested_sample_rate)) {
            esp_err_t err = i2s_audio_set_rate(requested_sample_rate);
            if (err == ESP_OK) {
                dsp_engine_set_sample_rate(requested_sample_rate);
                portENTER_CRITICAL(&audio_diag_mux);
                audio_diag.rate_applied_interval++;
                audio_diag.i2s_sample_rate = requested_sample_rate;
                portEXIT_CRITICAL(&audio_diag_mux);
            } else {
                portENTER_CRITICAL(&audio_diag_mux);
                audio_diag.rate_failed_interval++;
                audio_diag.last_failed_rate = requested_sample_rate;
                audio_diag.last_rate_error = err;
                portEXIT_CRITICAL(&audio_diag_mux);
                retry_sample_rate_change();
                vTaskDelay(pdMS_TO_TICKS(100));
            }
        }

        if (!audio_streaming) {
            last_audio_read_us = 0;
        }

        uint16_t avail = tud_audio_available();
        audio_diag_record_fifo_level(avail);
        audio_diag_sample_i2s_cushion();
        if (avail >= 6) {
            uint16_t to_read = avail;
            if (to_read > sizeof(usb_audio_buf)) {
                to_read = sizeof(usb_audio_buf);
            }
            to_read -= to_read % 6;

            uint16_t bytes_read = tud_audio_read(usb_audio_buf, to_read);
            if (bytes_read > 0) {
                int64_t read_time_us = esp_timer_get_time();
                if (audio_streaming && last_audio_read_us != 0) {
                    uint32_t read_gap_us =
                        (uint32_t)(read_time_us - last_audio_read_us);
                    portENTER_CRITICAL(&audio_diag_mux);
                    if (read_gap_us > audio_diag.max_read_gap_us) {
                        audio_diag.max_read_gap_us = read_gap_us;
                    }
                    portEXIT_CRITICAL(&audio_diag_mux);
                }
                last_audio_read_us = audio_streaming ? read_time_us : 0;

                size_t num_frames = bytes_read / 6;
                for (size_t i = 0; i < num_frames * 2; i++) {
                    const uint8_t *p = &usb_audio_buf[i * 3];
                    audio_buf[i] = (int32_t)(((uint32_t)p[0] << 8) |
                                             ((uint32_t)p[1] << 16) |
                                             ((uint32_t)p[2] << 24));
                }
                dsp_engine_process_i32(audio_buf, num_frames);
                size_t written = 0;
                i2s_audio_write(audio_buf, num_frames * 2 * sizeof(audio_buf[0]), &written, 20);
                audio_diag_record_i2s_write(written);
            }
        } else {
            vTaskDelay(1);
        }
    }
}

static void audio_status_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();
    uint32_t last_rx_bytes = 0;
    bool fifo_location_logged = false;

    while (1) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(5000));

        if (tud_mounted() && !fifo_location_logged) {
            tu_fifo_t *audio_fifo = tud_audio_get_ep_out_ff();
            bool fifo_is_internal =
                audio_fifo && esp_ptr_internal(audio_fifo->buffer);
            ESP_LOGI(TAG, "USB audio FIFO: internal=%d size=%uB",
                     fifo_is_internal,
                     (unsigned)CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ);
            fifo_location_logged = true;
        } else if (!tud_mounted()) {
            fifo_location_logged = false;
        }

        audio_diag_t snapshot = audio_diag_take_interval();
        uint32_t sample_rate = sample_rate_snapshot();
        dsp_engine_timing_t dsp_timing;
        dsp_engine_get_timing(&dsp_timing, true);
        uint16_t fifo_min = snapshot.fifo_min == UINT16_MAX ? 0 : snapshot.fifo_min;
        uint32_t rx_delta = snapshot.rx_bytes_total - last_rx_bytes;
        uint32_t empty_gap_max_ms = snapshot.empty_sofs_max;
        float cushion_min_ms =
            (float)snapshot.cushion_min_us / 1000.0f;
        float stream_elapsed_s = snapshot.stream_started_at_us != 0
            ? (float)(esp_timer_get_time() - snapshot.stream_started_at_us) /
                1000000.0f
            : 0.0f;
        bool cushion_valid = snapshot.cushion_min_us != INT64_MAX;

        ESP_LOGI(TAG,
                 "Audio status: stream=%d sr=%lu rx_packets=%lu rx_delta=%luB/5s "
                 "sof=%lu iso_out_rx=%lu iso_no_pkt_max=%lums@%.2fs "
                 "iso_incomplete=na fifo=%u..%u/%uB fifo_overrun_est=%lu "
                 "read_gap_max=%luus i2s_cushion_valid=%d "
                 "i2s_cushion_min_ms=%.2f stream_s=%.1f "
                 "rate_applied=%lu rate_failed=%lu last_rate=%lu/%ld "
                 "dsp_avg_us=%lu dsp_max_us=%lu dsp_budget_us=%lu "
                 "rebuild_max_us=%lu dsp_load_max_permille=%lu "
                 "dsp_frames_max=%lu",
                 audio_streaming,
                 (unsigned long)sample_rate,
                 (unsigned long)snapshot.rx_packets_total,
                 (unsigned long)rx_delta,
                 (unsigned long)snapshot.sof_interval,
                 (unsigned long)snapshot.iso_out_interval,
                 (unsigned long)empty_gap_max_ms,
                 (float)snapshot.empty_sofs_max_at_ms / 1000.0f,
                 (unsigned)fifo_min,
                 (unsigned)snapshot.fifo_max,
                 (unsigned)CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ,
                 (unsigned long)snapshot.fifo_overrun_estimate,
                 (unsigned long)snapshot.max_read_gap_us,
                 cushion_valid,
                 cushion_valid ? cushion_min_ms : 0.0f,
                 stream_elapsed_s,
                 (unsigned long)snapshot.rate_applied_interval,
                 (unsigned long)snapshot.rate_failed_interval,
                 (unsigned long)snapshot.last_failed_rate,
                 (long)snapshot.last_rate_error,
                 (unsigned long)dsp_timing.dsp_avg_us,
                 (unsigned long)dsp_timing.dsp_max_us,
                 (unsigned long)dsp_timing.dsp_budget_us,
                 (unsigned long)dsp_timing.rebuild_max_us,
                 (unsigned long)dsp_timing.load_max_permille,
                 (unsigned long)dsp_timing.frames_max);

        last_rx_bytes = snapshot.rx_bytes_total;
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

    tusb_rhport_init_t dev_init = {
        .role = TUSB_ROLE_DEVICE,
        .speed = TUSB_SPEED_FULL,
    };
    if (!tusb_init(BOARD_TUD_RHPORT, &dev_init)) {
        ESP_LOGE(TAG, "TinyUSB init failed!");
        return;
    }
    tud_sof_cb_enable(true);

    xTaskCreatePinnedToCore(usb_device_task, "usb_dev", 4096, NULL, 5, NULL, 0);
#if !CONFIG_USB_DAC_UAC_ONLY
    xTaskCreatePinnedToCore(cdc_control_task, "cdc_ctrl", 6144, NULL, 3, NULL, 0);
#endif
    xTaskCreatePinnedToCore(audio_status_task, "audio_status", 4096,
                            NULL, 1, NULL, 0);
    xTaskCreatePinnedToCore(audio_dsp_task, "audio_dsp", 8192, NULL, configMAX_PRIORITIES - 2, NULL, 1);

    ui_callbacks_t ui_cbs = {
        .get_sample_rate = ui_get_sr,
        .is_streaming = ui_is_streaming,
        .get_vol_db = ui_get_vol_db,
        .get_mute = ui_get_mute,
    };
    oled_ui_start(&ui_cbs);

#if CONFIG_USB_DAC_UAC_ONLY
    ESP_LOGI(TAG, "System ready. Native USB OTG exposes UAC2 only; CDC control is disabled.");
#else
    ESP_LOGI(TAG, "System ready. Connect Native USB OTG (GPIO19/20) to PC/Android.");
#endif
}
