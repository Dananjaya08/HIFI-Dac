#include "oled_ui.h"
#include "dsp_engine.h"
#include "preset_nvs.h"
#include "driver/i2c_master.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "oled_ui";

#define OLED_W 128
#define OLED_H 64
#define OLED_PAGES (OLED_H / 8)

static i2c_master_bus_handle_t i2c_bus = NULL;
static i2c_master_dev_handle_t oled_dev = NULL;
static bool oled_present = false;
static ui_callbacks_t ui_cbs = {0};

static uint8_t fb[OLED_W * OLED_PAGES];

// Minimal 5x7 ASCII font (0x20 .. 0x7E)
static const uint8_t font5x7[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, // ' '
    {0x00,0x00,0x5F,0x00,0x00}, // '!'
    {0x00,0x07,0x00,0x07,0x00}, // '"'
    {0x14,0x7F,0x14,0x7F,0x14}, // '#'
    {0x24,0x2A,0x7F,0x2A,0x12}, // '$'
    {0x23,0x13,0x08,0x64,0x62}, // '%'
    {0x36,0x49,0x55,0x22,0x50}, // '&'
    {0x00,0x05,0x03,0x00,0x00}, // '''
    {0x00,0x1C,0x22,0x41,0x00}, // '('
    {0x00,0x41,0x22,0x1C,0x00}, // ')'
    {0x14,0x08,0x3E,0x08,0x14}, // '*'
    {0x08,0x08,0x3E,0x08,0x08}, // '+'
    {0x00,0x50,0x30,0x00,0x00}, // ','
    {0x08,0x08,0x08,0x08,0x08}, // '-'
    {0x00,0x60,0x60,0x00,0x00}, // '.'
    {0x20,0x10,0x08,0x04,0x02}, // '/'
    {0x3E,0x51,0x49,0x45,0x3E}, // '0'
    {0x00,0x42,0x7F,0x40,0x00}, // '1'
    {0x42,0x61,0x51,0x49,0x46}, // '2'
    {0x21,0x41,0x45,0x4B,0x31}, // '3'
    {0x18,0x14,0x12,0x7F,0x10}, // '4'
    {0x27,0x45,0x45,0x45,0x39}, // '5'
    {0x3C,0x4A,0x49,0x49,0x30}, // '6'
    {0x01,0x71,0x09,0x05,0x03}, // '7'
    {0x36,0x49,0x49,0x49,0x36}, // '8'
    {0x06,0x49,0x49,0x29,0x1E}, // '9'
    {0x00,0x36,0x36,0x00,0x00}, // ':'
    {0x00,0x56,0x36,0x00,0x00}, // ';'
    {0x08,0x14,0x22,0x41,0x00}, // '<'
    {0x14,0x14,0x14,0x14,0x14}, // '='
    {0x00,0x41,0x22,0x14,0x08}, // '>'
    {0x02,0x01,0x51,0x09,0x06}, // '?'
    {0x32,0x49,0x79,0x41,0x3E}, // '@'
    {0x7E,0x11,0x11,0x11,0x7E}, // 'A'
    {0x7F,0x49,0x49,0x49,0x36}, // 'B'
    {0x3E,0x41,0x41,0x41,0x22}, // 'C'
    {0x7F,0x41,0x41,0x22,0x1C}, // 'D'
    {0x7F,0x49,0x49,0x49,0x41}, // 'E'
    {0x7F,0x09,0x09,0x09,0x01}, // 'F'
    {0x3E,0x41,0x49,0x49,0x7A}, // 'G'
    {0x7F,0x08,0x08,0x08,0x7F}, // 'H'
    {0x00,0x41,0x7F,0x41,0x00}, // 'I'
    {0x20,0x40,0x41,0x3F,0x01}, // 'J'
    {0x7F,0x08,0x14,0x22,0x41}, // 'K'
    {0x7F,0x40,0x40,0x40,0x40}, // 'L'
    {0x7F,0x02,0x0C,0x02,0x7F}, // 'M'
    {0x7F,0x04,0x08,0x10,0x7F}, // 'N'
    {0x3E,0x41,0x41,0x41,0x3E}, // 'O'
    {0x7F,0x09,0x09,0x09,0x06}, // 'P'
    {0x3E,0x41,0x51,0x21,0x5E}, // 'Q'
    {0x7F,0x09,0x19,0x29,0x46}, // 'R'
    {0x46,0x49,0x49,0x49,0x31}, // 'S'
    {0x01,0x01,0x7F,0x01,0x01}, // 'T'
    {0x3F,0x40,0x40,0x40,0x3F}, // 'U'
    {0x1F,0x20,0x40,0x20,0x1F}, // 'V'
    {0x3F,0x40,0x38,0x40,0x3F}, // 'W'
    {0x63,0x14,0x08,0x14,0x63}, // 'X'
    {0x07,0x08,0x70,0x08,0x07}, // 'Y'
    {0x61,0x51,0x49,0x45,0x43}, // 'Z'
    {0x00,0x7F,0x41,0x41,0x00}, // '['
    {0x02,0x04,0x08,0x10,0x20}, // '\'
    {0x00,0x41,0x41,0x7F,0x00}, // ']'
    {0x04,0x02,0x01,0x02,0x04}, // '^'
    {0x40,0x40,0x40,0x40,0x40}, // '_'
    {0x00,0x01,0x02,0x04,0x00}, // '`'
    {0x20,0x54,0x54,0x54,0x78}, // 'a'
    {0x7F,0x48,0x44,0x44,0x38}, // 'b'
    {0x38,0x44,0x44,0x44,0x20}, // 'c'
    {0x38,0x44,0x44,0x48,0x7F}, // 'd'
    {0x38,0x54,0x54,0x54,0x18}, // 'e'
    {0x08,0x7E,0x09,0x01,0x02}, // 'f'
    {0x0C,0x52,0x52,0x52,0x3E}, // 'g'
    {0x7F,0x08,0x04,0x04,0x78}, // 'h'
    {0x00,0x44,0x7D,0x40,0x00}, // 'i'
    {0x20,0x40,0x44,0x3D,0x00}, // 'j'
    {0x7F,0x10,0x28,0x44,0x00}, // 'k'
    {0x00,0x41,0x7F,0x40,0x00}, // 'l'
    {0x7C,0x04,0x18,0x04,0x78}, // 'm'
    {0x7C,0x08,0x04,0x04,0x78}, // 'n'
    {0x38,0x44,0x44,0x44,0x38}, // 'o'
    {0x7C,0x14,0x14,0x14,0x08}, // 'p'
    {0x08,0x14,0x14,0x18,0x7C}, // 'q'
    {0x7C,0x08,0x04,0x04,0x08}, // 'r'
    {0x48,0x54,0x54,0x54,0x20}, // 's'
    {0x04,0x3F,0x44,0x40,0x20}, // 't'
    {0x3C,0x40,0x40,0x20,0x7C}, // 'u'
    {0x1C,0x20,0x40,0x20,0x1C}, // 'v'
    {0x3C,0x40,0x30,0x40,0x3C}, // 'w'
    {0x44,0x28,0x10,0x28,0x44}, // 'x'
    {0x0C,0x50,0x50,0x50,0x3C}, // 'y'
    {0x44,0x64,0x54,0x4C,0x44}, // 'z'
    {0x00,0x08,0x36,0x41,0x00}, // '{'
    {0x00,0x00,0x7F,0x00,0x00}, // '|'
    {0x00,0x41,0x36,0x08,0x00}, // '}'
    {0x10,0x08,0x08,0x10,0x08}, // '~'
};

static esp_err_t oled_cmd(uint8_t c)
{
    uint8_t buf[2] = {0x00, c};
    return i2c_master_transmit(oled_dev, buf, 2, 50);
}

static bool oled_hw_init(void)
{
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = OLED_I2C_SDA,
        .scl_io_num = OLED_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    if (i2c_new_master_bus(&bus_cfg, &i2c_bus) != ESP_OK) {
        return false;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = OLED_I2C_ADDR,
        .scl_speed_hz = 400000,
    };
    if (i2c_master_bus_add_device(i2c_bus, &dev_cfg, &oled_dev) != ESP_OK) {
        return false;
    }

    if (i2c_master_probe(i2c_bus, OLED_I2C_ADDR, 50) != ESP_OK) {
        ESP_LOGW(TAG, "OLED SSD1306/1315 not found at 0x%02X (SDA=%d, SCL=%d)",
                 OLED_I2C_ADDR, OLED_I2C_SDA, OLED_I2C_SCL);
        return false;
    }

    static const uint8_t init_seq[] = {
        0xAE,       // Display OFF
        0xD5, 0x80, // Clock divide
        0xA8, 0x3F, // Multiplex 1/64
        0xD3, 0x00, // Display offset
        0x40,       // Start line 0
        0x8D, 0x14, // Charge pump ON
        0x20, 0x00, // Horizontal addressing mode
        0xA1,       // Segment remap: tested OLED orientation
        0xC8,       // COM scan dec: tested OLED orientation
        0xDA, 0x12, // COM pins
        0x81, 0xCF, // Contrast
        0xD9, 0xF1, // Precharge
        0xDB, 0x40, // VCOMH
        0xA4,       // Resume RAM
        0xA6,       // Normal display
        0xAF        // Display ON
    };

    for (size_t i = 0; i < sizeof(init_seq); i++) {
        if (oled_cmd(init_seq[i]) != ESP_OK) {
            return false;
        }
    }
    ESP_LOGI(TAG, "OLED SSD1306/1315 initialized at 0x%02X", OLED_I2C_ADDR);
    return true;
}

static void oled_flush(void)
{
    if (!oled_present) return;
    oled_cmd(0x21); oled_cmd(0); oled_cmd(OLED_W - 1);
    oled_cmd(0x22); oled_cmd(0); oled_cmd(OLED_PAGES - 1);

    uint8_t pkt[1 + OLED_W];
    pkt[0] = 0x40;
    for (int page = 0; page < OLED_PAGES; page++) {
        memcpy(&pkt[1], &fb[page * OLED_W], OLED_W);
        i2c_master_transmit(oled_dev, pkt, sizeof(pkt), 50);
    }
}

static void fb_clear(void)
{
    memset(fb, 0, sizeof(fb));
}

static void fb_pixel(int x, int y, bool on)
{
    if (x < 0 || x >= OLED_W || y < 0 || y >= OLED_H) return;
    int idx = (y / 8) * OLED_W + x;
    if (on) fb[idx] |= (1 << (y & 7));
    else    fb[idx] &= ~(1 << (y & 7));
}

static void fb_hline(int x, int y, int w)
{
    for (int i = 0; i < w; i++) fb_pixel(x + i, y, true);
}

static void fb_draw_char(int x, int y, char c, uint8_t scale, bool inv)
{
    if (c < 0x20 || c > 0x7E) c = '?';
    const uint8_t *glyph = font5x7[c - 0x20];
    for (int col = 0; col < 6; col++) {
        uint8_t bits = (col < 5) ? glyph[col] : 0;
        for (int row = 0; row < 8; row++) {
            bool on = (bits & (1 << row)) != 0;
            if (inv) on = !on;
            if (scale == 1) {
                fb_pixel(x + col, y + row, on);
            } else {
                for (int dx = 0; dx < scale; dx++)
                    for (int dy = 0; dy < scale; dy++)
                        fb_pixel(x + col * scale + dx, y + row * scale + dy, on);
            }
        }
    }
}

static void fb_text(int x, int y, const char *s, uint8_t scale, bool inv)
{
    while (*s) {
        fb_draw_char(x, y, *s++, scale, inv);
        x += 6 * scale;
    }
}

//--------------------------------------------------------------------+
// 4-Key Driver (Active-LOW, Internal Pull-Up)
//--------------------------------------------------------------------+
typedef enum {
    KEY_NONE = 0,
    KEY_UP,
    KEY_DOWN,
    KEY_OK,
    KEY_BACK,
} key_event_t;

static void keys_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << KEY_PIN_UP) | (1ULL << KEY_PIN_DOWN) |
                        (1ULL << KEY_PIN_OK) | (1ULL << KEY_PIN_BACK),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);
}

static key_event_t keys_poll(void)
{
    static const int pins[4] = { KEY_PIN_UP, KEY_PIN_DOWN, KEY_PIN_OK, KEY_PIN_BACK };
    static uint8_t prev[4] = {1, 1, 1, 1};
    static TickType_t last_tick[4] = {0};

    TickType_t now = xTaskGetTickCount();
    for (int i = 0; i < 4; i++) {
        uint8_t cur = (uint8_t)gpio_get_level(pins[i]);
        if (cur == 0 && prev[i] == 1 && (now - last_tick[i]) > pdMS_TO_TICKS(160)) {
            last_tick[i] = now;
            prev[i] = cur;
            return (key_event_t)(KEY_UP + i);
        }
        prev[i] = cur;
    }
    return KEY_NONE;
}

//--------------------------------------------------------------------+
// UI Menu State Machine
//--------------------------------------------------------------------+
typedef enum {
    SCR_HOME = 0,
    SCR_MENU,
    SCR_PRESET,
    SCR_STAGE,
    SCR_PREAMP,
    SCR_PEQ,
} screen_t;

static screen_t screen = SCR_HOME;
static int menu_idx = 0;
static int stage_item = 0;     // 0:Enable, 1:Width, 2:Crossfeed
static int peq_band_idx = 0;
static bool peq_editing = false;
static char toast_msg[24] = {0};
static TickType_t toast_until = 0;
static volatile int injected_key = KEY_NONE;

static void show_toast(const char *msg)
{
    snprintf(toast_msg, sizeof(toast_msg), "%s", msg);
    toast_until = xTaskGetTickCount() + pdMS_TO_TICKS(1200);
}

static void handle_key(key_event_t k)
{
    if (k == KEY_NONE) return;
    ESP_LOGI(TAG, "Key=%d (1:UP 2:DN 3:OK 4:BK) screen=%d menu=%d", k, screen, menu_idx);

    dsp_preset_t p;
    dsp_engine_get_preset(&p);

    if (screen == SCR_HOME) {
        if (k == KEY_UP || k == KEY_DOWN) {
            int id = (int)preset_nvs_get_active_id();
            id = (k == KEY_UP) ? (id + 1) % PRESET_MAX_COUNT : (id + PRESET_MAX_COUNT - 1) % PRESET_MAX_COUNT;
            if (preset_nvs_load((uint8_t)id, &p) == ESP_OK) {
                dsp_engine_apply_preset(&p);
                show_toast(p.name);
            }
        } else if (k == KEY_OK) {
            screen = SCR_MENU;
        } else if (k == KEY_BACK) {
            p.stage.enabled = !p.stage.enabled;
            dsp_engine_set_stage(&p.stage);
            show_toast(p.stage.enabled ? "Stage: ON" : "Stage: OFF");
        }
    } else if (screen == SCR_MENU) {
        if (k == KEY_UP) menu_idx = (menu_idx + 4) % 5;
        else if (k == KEY_DOWN) menu_idx = (menu_idx + 1) % 5;
        else if (k == KEY_BACK) screen = SCR_HOME;
        else if (k == KEY_OK) {
            if (menu_idx == 0) screen = SCR_PRESET;
            else if (menu_idx == 1) screen = SCR_STAGE;
            else if (menu_idx == 2) screen = SCR_PREAMP;
            else if (menu_idx == 3) { screen = SCR_PEQ; peq_editing = false; }
            else if (menu_idx == 4) {
                uint8_t id = preset_nvs_get_active_id();
                preset_nvs_save(id, &p);
                show_toast("Saved to Flash!");
                screen = SCR_HOME;
            }
        }
    } else if (screen == SCR_PRESET) {
        int id = (int)preset_nvs_get_active_id();
        if (k == KEY_UP) id = (id + 1) % PRESET_MAX_COUNT;
        else if (k == KEY_DOWN) id = (id + PRESET_MAX_COUNT - 1) % PRESET_MAX_COUNT;
        else if (k == KEY_OK || k == KEY_BACK) { screen = SCR_MENU; return; }
        if (preset_nvs_load((uint8_t)id, &p) == ESP_OK) dsp_engine_apply_preset(&p);
    } else if (screen == SCR_STAGE) {
        if (k == KEY_BACK) { screen = SCR_MENU; return; }
        if (k == KEY_OK) { stage_item = (stage_item + 1) % 3; return; }
        int dir = (k == KEY_UP) ? 1 : -1;
        if (stage_item == 0) p.stage.enabled = !p.stage.enabled;
        else if (stage_item == 1) p.stage.width += dir * 0.05f;
        else if (stage_item == 2) p.stage.crossfeed += dir * 0.05f;
        if (p.stage.width < 0.0f) p.stage.width = 0.0f;
        if (p.stage.width > 1.6f) p.stage.width = 1.6f;
        if (p.stage.crossfeed < 0.0f) p.stage.crossfeed = 0.0f;
        if (p.stage.crossfeed > 0.6f) p.stage.crossfeed = 0.6f;
        dsp_engine_set_stage(&p.stage);
    } else if (screen == SCR_PREAMP) {
        if (k == KEY_BACK || k == KEY_OK) { screen = SCR_MENU; return; }
        p.preamp_db += (k == KEY_UP) ? 0.5f : -0.5f;
        dsp_engine_set_preamp(p.preamp_db);
    } else if (screen == SCR_PEQ) {
        if (k == KEY_BACK) {
            if (peq_editing) peq_editing = false;
            else screen = SCR_MENU;
            return;
        }
        if (k == KEY_OK) { peq_editing = !peq_editing; return; }
        if (!peq_editing) {
            peq_band_idx = (k == KEY_UP) ? (peq_band_idx + 1) % PEQ_MAX_BANDS
                                         : (peq_band_idx + PEQ_MAX_BANDS - 1) % PEQ_MAX_BANDS;
        } else {
            peq_band_t b = p.bands[peq_band_idx];
            b.gain_db += (k == KEY_UP) ? 0.5f : -0.5f;
            if (b.gain_db > 12.0f) b.gain_db = 12.0f;
            if (b.gain_db < -12.0f) b.gain_db = -12.0f;
            dsp_engine_set_band((uint8_t)peq_band_idx, &b);
        }
    }
}

static void render_ui(void)
{
    if (!oled_present) return;
    fb_clear();

    dsp_preset_t p;
    dsp_engine_get_preset(&p);
    char line[32];

    if (xTaskGetTickCount() < toast_until) {
        fb_text(4, 24, toast_msg, 1, false);
        oled_flush();
        return;
    }

    if (screen == SCR_HOME) {
        uint32_t sr = ui_cbs.get_sample_rate ? ui_cbs.get_sample_rate() : 48000;
        bool strm = ui_cbs.is_streaming ? ui_cbs.is_streaming() : false;
        float vol = ui_cbs.get_vol_db ? ui_cbs.get_vol_db() : 0.0f;
        int mute = ui_cbs.get_mute ? ui_cbs.get_mute() : 0;

        snprintf(line, sizeof(line), "USB DAC %s", strm ? "[PLAY]" : "[IDLE]");
        fb_text(0, 0, line, 1, false);
        fb_hline(0, 10, 128);

        snprintf(line, sizeof(line), "%lu.%luk/16b", (unsigned long)(sr / 1000), (unsigned long)((sr % 1000) / 100));
        fb_text(0, 15, line, 2, false);

        snprintf(line, sizeof(line), "P%u: %s", preset_nvs_get_active_id(), p.name);
        fb_text(0, 36, line, 1, false);

        if (mute) snprintf(line, sizeof(line), "MUTE   STG:%s", p.stage.enabled ? "ON" : "OFF");
        else      snprintf(line, sizeof(line), "%.0fdB  STG:%s", (double)vol, p.stage.enabled ? "ON" : "OFF");
        fb_text(0, 52, line, 1, false);
    } else if (screen == SCR_MENU) {
        static const char *items[5] = { "1. Preset", "2. Soundstage", "3. Preamp", "4. 15-Band PEQ", "5. Save Flash" };
        fb_text(0, 0, "MENU (OK=Sel)", 1, false);
        fb_hline(0, 10, 128);
        for (int i = 0; i < 5; i++) {
            fb_text(0, 13 + i * 10, items[i], 1, (i == menu_idx));
        }
    } else if (screen == SCR_PRESET) {
        fb_text(0, 0, "SELECT PRESET", 1, false);
        fb_hline(0, 10, 128);
        snprintf(line, sizeof(line), "[%u] %s", preset_nvs_get_active_id(), p.name);
        fb_text(0, 26, line, 1, false);
    } else if (screen == SCR_STAGE) {
        fb_text(0, 0, "SOUNDSTAGE DSP", 1, false);
        fb_hline(0, 10, 128);
        snprintf(line, sizeof(line), "Enable: %s", p.stage.enabled ? "ON" : "OFF");
        fb_text(0, 16, line, 1, stage_item == 0);
        snprintf(line, sizeof(line), "Width : %.2f", (double)p.stage.width);
        fb_text(0, 28, line, 1, stage_item == 1);
        snprintf(line, sizeof(line), "Xfeed : %.2f", (double)p.stage.crossfeed);
        fb_text(0, 40, line, 1, stage_item == 2);
    } else if (screen == SCR_PREAMP) {
        fb_text(0, 0, "PREAMP GAIN", 1, false);
        fb_hline(0, 10, 128);
        snprintf(line, sizeof(line), "%+.1f dB", (double)p.preamp_db);
        fb_text(16, 26, line, 2, false);
    } else if (screen == SCR_PEQ) {
        peq_band_t b = p.bands[peq_band_idx];
        fb_text(0, 0, peq_editing ? "PEQ [EDIT GAIN]" : "PEQ [BAND SEL]", 1, false);
        fb_hline(0, 10, 128);
        snprintf(line, sizeof(line), "Band %d/%d", peq_band_idx + 1, PEQ_MAX_BANDS);
        fb_text(0, 16, line, 1, false);
        snprintf(line, sizeof(line), "Freq: %.0f Hz", (double)b.freq);
        fb_text(0, 28, line, 1, false);
        snprintf(line, sizeof(line), "Gain: %+.1f dB", (double)b.gain_db);
        fb_text(0, 40, line, 1, peq_editing);
    }

    oled_flush();
}

static void ui_task(void *arg)
{
    (void)arg;
    keys_init();
    oled_present = oled_hw_init();

    while (1) {
        key_event_t k = keys_poll();
        if (k == KEY_NONE && injected_key != KEY_NONE) {
            k = (key_event_t)injected_key;
            injected_key = KEY_NONE;
        }
        handle_key(k);
        render_ui();
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void oled_ui_copy_fb(uint8_t out_fb[1024])
{
    if (out_fb) {
        memcpy(out_fb, fb, sizeof(fb));
    }
}

void oled_ui_inject_key(int key_code)
{
    if (key_code >= KEY_UP && key_code <= KEY_BACK) {
        injected_key = key_code;
    }
}

void oled_ui_set_flip(int mode)
{
    if (!oled_present) return;
    uint8_t seg = (mode == 0 || mode == 2) ? 0xA1 : 0xA0;
    uint8_t com = (mode == 0 || mode == 3) ? 0xC8 : 0xC0;
    oled_cmd(seg);
    oled_cmd(com);
}

void oled_ui_start(const ui_callbacks_t *cbs)
{
    if (cbs) {
        ui_cbs = *cbs;
    }
    xTaskCreatePinnedToCore(ui_task, "oled_ui", 4096, NULL, 2, NULL, 0);
}
