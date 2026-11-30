#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_private/usb_phy.h"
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
static const uint32_t sample_rates[] = {44100, 48000, 88200};
#define N_SAMPLE_RATES TU_ARRAY_SIZE(sample_rates)

static uint32_t current_sample_rate = 48000;
static bool rate_changed = false;
static portMUX_TYPE sample_rate_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool audio_streaming = false;
static volatile uint32_t audio_rx_bytes_total = 0;
static volatile uint32_t audio_rx_packets_total = 0;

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

bool tud_audio_rx_done_isr(uint8_t rhport, uint16_t n_bytes_received,
                           uint8_t func_id, uint8_t ep_out, uint8_t cur_alt_setting)
{
    (void)rhport;
    (void)func_id;
    (void)ep_out;
    (void)cur_alt_setting;
    audio_rx_packets_total++;
    audio_rx_bytes_total += n_bytes_received;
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
        audio_streaming = false;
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
        audio_streaming = alt != 0;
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
static uint8_t usb_audio_buf[CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ];
static int32_t audio_buf[CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ / 3];

static void audio_dsp_task(void *arg)
{
    (void)arg;
    TickType_t last_audio_log = 0;
    uint32_t last_rx_bytes = 0;
    uint32_t requested_sample_rate;
    ESP_LOGI(TAG, "Audio DSP task running on Core %d", xPortGetCoreID());

    while (1) {
        if (take_sample_rate_change(&requested_sample_rate)) {
            esp_err_t err = i2s_audio_set_rate(requested_sample_rate);
            if (err == ESP_OK) {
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

        TickType_t now = xTaskGetTickCount();
        if (now - last_audio_log >= pdMS_TO_TICKS(5000)) {
            uint32_t rx_bytes = audio_rx_bytes_total;
            uint32_t sample_rate = sample_rate_snapshot();
            ESP_LOGI(TAG, "Audio status: streaming=%d sr=%lu rx_packets=%lu rx_delta=%lu bytes",
                     audio_streaming,
                     (unsigned long)sample_rate,
                     (unsigned long)audio_rx_packets_total,
                     (unsigned long)(rx_bytes - last_rx_bytes));
            last_rx_bytes = rx_bytes;
            last_audio_log = now;
        }

        uint16_t avail = tud_audio_available();
        if (avail >= 6) {
            uint16_t to_read = avail;
            if (to_read > sizeof(usb_audio_buf)) {
                to_read = sizeof(usb_audio_buf);
            }
            to_read -= to_read % 6;

            uint16_t bytes_read = tud_audio_read(usb_audio_buf, to_read);
            if (bytes_read > 0) {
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
            }
        } else {
            vTaskDelay(1);
        }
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

    xTaskCreatePinnedToCore(usb_device_task, "usb_dev", 4096, NULL, 5, NULL, 0);
#if !CONFIG_USB_DAC_UAC_ONLY
    xTaskCreatePinnedToCore(cdc_control_task, "cdc_ctrl", 6144, NULL, 3, NULL, 0);
#endif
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
