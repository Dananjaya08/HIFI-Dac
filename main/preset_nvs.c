#include "preset_nvs.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "preset_nvs";
static const char *NVS_NS = "dac_presets";

static uint8_t active_preset_id = 0;

static const float std_15_freqs[PEQ_MAX_BANDS] = {
    25, 40, 63, 100, 160, 250, 400, 630, 1000, 1600, 2500, 4000, 6300, 10000, 16000
};

static void make_base_preset(dsp_preset_t *p, const char *name)
{
    memset(p, 0, sizeof(dsp_preset_t));
    snprintf(p->name, sizeof(p->name), "%s", name);
    p->preamp_db = 0.0f;
    for (int i = 0; i < PEQ_MAX_BANDS; i++) {
        p->bands[i].type = PEQ_PEAKING;
        p->bands[i].freq = std_15_freqs[i];
        p->bands[i].gain_db = 0.0f;
        p->bands[i].q = 1.41f;
        p->bands[i].enabled = true;
    }
    p->stage.enabled = false;
    p->stage.width = 1.0f;
    p->stage.crossfeed = 0.0f;
}

static void init_factory_presets(nvs_handle_t h)
{
    dsp_preset_t p;

    // 0: Flat
    make_base_preset(&p, "Flat (Bypass)");
    nvs_set_blob(h, "preset_0", &p, sizeof(p));

    // 1: Harman IEM Target
    make_base_preset(&p, "Harman IEM");
    p.preamp_db = -3.5f;
    p.bands[1].gain_db = 3.0f;   // 40 Hz
    p.bands[2].gain_db = 2.5f;   // 63 Hz
    p.bands[4].gain_db = -1.5f;  // 160 Hz
    p.bands[11].gain_db = 2.0f;  // 4000 Hz
    p.bands[12].gain_db = 1.5f;  // 6300 Hz
    nvs_set_blob(h, "preset_1", &p, sizeof(p));

    // 2: Vocal Clarity
    make_base_preset(&p, "Vocal Clarity");
    p.preamp_db = -2.5f;
    p.bands[3].gain_db = -1.5f;  // 100 Hz
    p.bands[8].gain_db = 2.0f;   // 1000 Hz
    p.bands[10].gain_db = 2.5f;  // 2500 Hz
    p.bands[11].gain_db = 1.5f;  // 4000 Hz
    nvs_set_blob(h, "preset_2", &p, sizeof(p));

    // 3: Warm Bass
    make_base_preset(&p, "Warm Bass");
    p.preamp_db = -4.0f;
    p.bands[0].type = PEQ_LOW_SHELF;
    p.bands[0].freq = 80.0f;
    p.bands[0].gain_db = 4.0f;
    p.bands[0].q = 0.71f;
    p.bands[3].gain_db = 1.5f;
    p.bands[12].gain_db = -1.5f;
    nvs_set_blob(h, "preset_3", &p, sizeof(p));

    // 4: Wide Soundstage
    make_base_preset(&p, "Wide Stage");
    p.preamp_db = -1.5f;
    p.stage.enabled = true;
    p.stage.width = 1.30f;
    p.stage.crossfeed = 0.28f;
    nvs_set_blob(h, "preset_4", &p, sizeof(p));

    // 5..9: User slots
    for (int i = 5; i < PRESET_MAX_COUNT; i++) {
        char key[16];
        char name[24];
        snprintf(key, sizeof(key), "preset_%d", i);
        snprintf(name, sizeof(name), "User %d", i - 4);
        make_base_preset(&p, name);
        nvs_set_blob(h, key, &p, sizeof(p));
    }

    uint8_t def_id = 0;
    nvs_set_u8(h, "active_id", def_id);
    nvs_commit(h);
    ESP_LOGI(TAG, "Initialized 10 factory/user presets in NVS");
}

esp_err_t preset_nvs_init(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }

    size_t sz = sizeof(dsp_preset_t);
    err = nvs_get_blob(h, "preset_0", NULL, &sz);
    if (err == ESP_ERR_NVS_NOT_FOUND || sz != sizeof(dsp_preset_t)) {
        init_factory_presets(h);
    }

    if (nvs_get_u8(h, "active_id", &active_preset_id) != ESP_OK || active_preset_id >= PRESET_MAX_COUNT) {
        active_preset_id = 0;
    }

    nvs_close(h);
    ESP_LOGI(TAG, "NVS Presets ready (active_id=%u)", active_preset_id);
    return ESP_OK;
}

uint8_t preset_nvs_get_active_id(void)
{
    return active_preset_id;
}

esp_err_t preset_nvs_load(uint8_t id, dsp_preset_t *out_preset)
{
    if (id >= PRESET_MAX_COUNT || !out_preset) {
        return ESP_ERR_INVALID_ARG;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    char key[16];
    snprintf(key, sizeof(key), "preset_%u", id);
    size_t sz = sizeof(dsp_preset_t);
    err = nvs_get_blob(h, key, out_preset, &sz);
    if (err == ESP_OK) {
        active_preset_id = id;
        nvs_set_u8(h, "active_id", id);
        nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

esp_err_t preset_nvs_save(uint8_t id, const dsp_preset_t *preset)
{
    if (id >= PRESET_MAX_COUNT || !preset) {
        return ESP_ERR_INVALID_ARG;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    char key[16];
    snprintf(key, sizeof(key), "preset_%u", id);
    err = nvs_set_blob(h, key, preset, sizeof(dsp_preset_t));
    if (err == ESP_OK) {
        active_preset_id = id;
        nvs_set_u8(h, "active_id", id);
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

esp_err_t preset_nvs_get_name(uint8_t id, char *out_name, size_t max_len)
{
    dsp_preset_t p;
    if (id >= PRESET_MAX_COUNT || !out_name || max_len == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READONLY, &h);
    if (err != ESP_OK) return err;

    char key[16];
    snprintf(key, sizeof(key), "preset_%u", id);
    size_t sz = sizeof(dsp_preset_t);
    err = nvs_get_blob(h, key, &p, &sz);
    if (err == ESP_OK) {
        snprintf(out_name, max_len, "%s", p.name);
    }
    nvs_close(h);
    return err;
}
