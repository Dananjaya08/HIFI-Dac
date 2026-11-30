#include "i2s_audio.h"
#include "driver/i2s_common.h"
#include "driver/i2s_std.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

static const char *TAG = "i2s_audio";
#define I2S_DMA_DESC_NUM 8
#define I2S_DMA_FRAME_NUM 256
static i2s_chan_handle_t tx_handle = NULL;
static uint32_t current_rate = 48000;
static bool tx_enabled = false;
static DRAM_ATTR uint32_t completed_dma_buffers;

static bool IRAM_ATTR i2s_tx_on_sent(i2s_chan_handle_t handle,
                                     i2s_event_data_t *event,
                                     void *user_ctx)
{
    (void)handle;
    (void)event;
    (void)user_ctx;
    __atomic_fetch_add(&completed_dma_buffers, 1, __ATOMIC_RELAXED);
    return false;
}

esp_err_t i2s_audio_init(uint32_t sample_rate)
{
    __atomic_store_n(&current_rate, sample_rate, __ATOMIC_RELAXED);

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = I2S_DMA_DESC_NUM;
    chan_cfg.dma_frame_num = I2S_DMA_FRAME_NUM;
    chan_cfg.auto_clear = true;

    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, &tx_handle, NULL));

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = I2S_PIN_BCK,
            .ws   = I2S_PIN_WS,
            .dout = I2S_PIN_DO,
            .din  = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv   = false,
            },
        },
    };

    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx_handle, &std_cfg));
    const i2s_event_callbacks_t callbacks = {
        .on_sent = i2s_tx_on_sent,
    };
    ESP_ERROR_CHECK(i2s_channel_register_event_callback(tx_handle, &callbacks, NULL));
    ESP_ERROR_CHECK(i2s_channel_enable(tx_handle));
    tx_enabled = true;

    ESP_LOGI(TAG, "I2S initialized @ %lu Hz (32-bit stereo), BCK=%d WS=%d DO=%d",
             (unsigned long)sample_rate, I2S_PIN_BCK, I2S_PIN_WS, I2S_PIN_DO);
    ESP_LOGI(TAG, "I2S DMA depth: %u x %u = %u stereo frames (%.2f ms @ %lu Hz)",
             I2S_DMA_DESC_NUM, I2S_DMA_FRAME_NUM,
             I2S_DMA_DESC_NUM * I2S_DMA_FRAME_NUM,
             1000.0f * I2S_DMA_DESC_NUM * I2S_DMA_FRAME_NUM / sample_rate,
             (unsigned long)sample_rate);
    return ESP_OK;
}

esp_err_t i2s_audio_set_rate(uint32_t sample_rate)
{
    if (!tx_handle) {
        return ESP_ERR_INVALID_STATE;
    }
    if (sample_rate == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    uint32_t active_rate = i2s_audio_get_rate();
    if (sample_rate == active_rate && tx_enabled) {
        return ESP_OK;
    }

    ESP_LOGI(TAG, "Switching I2S sample rate: %lu -> %lu Hz",
             (unsigned long)active_rate, (unsigned long)sample_rate);

    esp_err_t err;
    if (tx_enabled) {
        err = i2s_channel_disable(tx_handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to disable I2S channel: %s", esp_err_to_name(err));
            return err;
        }
        tx_enabled = false;
    }

    if (sample_rate != active_rate) {
        i2s_std_clk_config_t clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate);
        err = i2s_channel_reconfig_std_clock(tx_handle, &clk_cfg);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to reconfigure I2S clock: %s", esp_err_to_name(err));
            return err;
        }
        __atomic_store_n(&current_rate, sample_rate, __ATOMIC_RELAXED);
    }

    err = i2s_channel_enable(tx_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to re-enable I2S channel: %s", esp_err_to_name(err));
        return err;
    }
    tx_enabled = true;
    return ESP_OK;
}

uint32_t i2s_audio_get_rate(void)
{
    return __atomic_load_n(&current_rate, __ATOMIC_RELAXED);
}

uint32_t i2s_audio_get_completed_dma_frames(void)
{
    return __atomic_load_n(&completed_dma_buffers, __ATOMIC_RELAXED) *
           I2S_DMA_FRAME_NUM;
}

void i2s_audio_reset_completed_dma_buffers(void)
{
    __atomic_store_n(&completed_dma_buffers, 0, __ATOMIC_RELAXED);
}

esp_err_t i2s_audio_write(const void *src, size_t size, size_t *bytes_written, uint32_t timeout_ms)
{
    if (!tx_handle) {
        return ESP_ERR_INVALID_STATE;
    }
    return i2s_channel_write(tx_handle, src, size, bytes_written, pdMS_TO_TICKS(timeout_ms));
}
