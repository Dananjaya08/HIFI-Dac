#include "cdc_protocol.h"
#include "dsp_engine.h"
#include "preset_nvs.h"
#include "oled_ui.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

static char *make_err(const char *msg)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", false);
    cJSON_AddStringToObject(root, "err", msg);
    char *out = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return out;
}

static char *make_ok(void)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    char *out = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return out;
}

static char *build_state_json(const cdc_audio_status_t *status)
{
    dsp_preset_t p;
    dsp_engine_get_preset(&p);

    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddNumberToObject(root, "sr", (double)status->sample_rate);
    cJSON_AddNumberToObject(root, "bits", 24);
    cJSON_AddBoolToObject(root, "streaming", status->streaming);
    cJSON_AddNumberToObject(root, "vol_db", (double)status->vol_db);
    cJSON_AddNumberToObject(root, "mute", status->mute);
    cJSON_AddNumberToObject(root, "preset", preset_nvs_get_active_id());
    cJSON_AddStringToObject(root, "preset_name", p.name);
    cJSON_AddNumberToObject(root, "preamp", (double)p.preamp_db);

    cJSON *stage = cJSON_AddObjectToObject(root, "stage");
    cJSON_AddBoolToObject(stage, "en", p.stage.enabled);
    cJSON_AddNumberToObject(stage, "width", (double)p.stage.width);
    cJSON_AddNumberToObject(stage, "crossfeed", (double)p.stage.crossfeed);

    cJSON *peq = cJSON_AddArrayToObject(root, "peq");
    for (int i = 0; i < PEQ_MAX_BANDS; i++) {
        cJSON *b = cJSON_CreateObject();
        cJSON_AddNumberToObject(b, "b", i);
        cJSON_AddNumberToObject(b, "t", p.bands[i].type);
        cJSON_AddNumberToObject(b, "f", (double)p.bands[i].freq);
        cJSON_AddNumberToObject(b, "g", (double)p.bands[i].gain_db);
        cJSON_AddNumberToObject(b, "q", (double)p.bands[i].q);
        cJSON_AddBoolToObject(b, "en", p.bands[i].enabled);
        cJSON_AddItemToArray(peq, b);
    }

    char *out = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return out;
}

char *cdc_protocol_handle_line(const char *json_line, const cdc_audio_status_t *status)
{
    cJSON *req = cJSON_Parse(json_line);
    if (!req) {
        return make_err("invalid_json");
    }

    cJSON *cmd_item = cJSON_GetObjectItem(req, "cmd");
    if (!cJSON_IsString(cmd_item)) {
        cJSON_Delete(req);
        return make_err("missing_cmd");
    }

    const char *cmd = cmd_item->valuestring;
    char *resp = NULL;

    if (strcmp(cmd, "get_state") == 0) {
        resp = build_state_json(status);
    } else if (strcmp(cmd, "set_peq") == 0) {
        cJSON *band_item = cJSON_GetObjectItem(req, "band");
        if (!cJSON_IsNumber(band_item) || band_item->valueint < 0 || band_item->valueint >= PEQ_MAX_BANDS) {
            resp = make_err("invalid_band");
        } else {
            uint8_t idx = (uint8_t)band_item->valueint;
            dsp_preset_t p;
            dsp_engine_get_preset(&p);
            peq_band_t b = p.bands[idx];

            cJSON *v;
            if (cJSON_IsNumber((v = cJSON_GetObjectItem(req, "type")))) b.type = (uint8_t)v->valueint;
            if (cJSON_IsNumber((v = cJSON_GetObjectItem(req, "freq")))) b.freq = (float)v->valuedouble;
            if (cJSON_IsNumber((v = cJSON_GetObjectItem(req, "gain")))) b.gain_db = (float)v->valuedouble;
            if (cJSON_IsNumber((v = cJSON_GetObjectItem(req, "q"))))    b.q = (float)v->valuedouble;
            if (cJSON_IsBool((v = cJSON_GetObjectItem(req, "en"))))     b.enabled = cJSON_IsTrue(v);

            dsp_engine_set_band(idx, &b);
            resp = make_ok();
        }
    } else if (strcmp(cmd, "set_preamp") == 0) {
        cJSON *g = cJSON_GetObjectItem(req, "gain");
        if (!cJSON_IsNumber(g)) {
            resp = make_err("missing_gain");
        } else {
            dsp_engine_set_preamp((float)g->valuedouble);
            resp = make_ok();
        }
    } else if (strcmp(cmd, "set_stage") == 0) {
        dsp_preset_t p;
        dsp_engine_get_preset(&p);
        soundstage_cfg_t st = p.stage;

        cJSON *v;
        if (cJSON_IsBool((v = cJSON_GetObjectItem(req, "en"))))         st.enabled = cJSON_IsTrue(v);
        if (cJSON_IsNumber((v = cJSON_GetObjectItem(req, "width"))))    st.width = (float)v->valuedouble;
        if (cJSON_IsNumber((v = cJSON_GetObjectItem(req, "crossfeed")))) st.crossfeed = (float)v->valuedouble;

        dsp_engine_set_stage(&st);
        resp = make_ok();
    } else if (strcmp(cmd, "load_preset") == 0) {
        cJSON *id = cJSON_GetObjectItem(req, "id");
        if (!cJSON_IsNumber(id) || id->valueint < 0 || id->valueint >= PRESET_MAX_COUNT) {
            resp = make_err("invalid_preset_id");
        } else {
            dsp_preset_t p;
            if (preset_nvs_load((uint8_t)id->valueint, &p) == ESP_OK) {
                dsp_engine_apply_preset(&p);
                resp = build_state_json(status);
            } else {
                resp = make_err("nvs_load_failed");
            }
        }
    } else if (strcmp(cmd, "save_preset") == 0) {
        cJSON *id = cJSON_GetObjectItem(req, "id");
        if (!cJSON_IsNumber(id) || id->valueint < 0 || id->valueint >= PRESET_MAX_COUNT) {
            resp = make_err("invalid_preset_id");
        } else {
            dsp_preset_t p;
            dsp_engine_get_preset(&p);
            cJSON *name = cJSON_GetObjectItem(req, "name");
            if (cJSON_IsString(name) && strlen(name->valuestring) > 0) {
                snprintf(p.name, sizeof(p.name), "%s", name->valuestring);
                dsp_engine_apply_preset(&p);
            }
            if (preset_nvs_save((uint8_t)id->valueint, &p) == ESP_OK) {
                resp = make_ok();
            } else {
                resp = make_err("nvs_save_failed");
            }
        }
    } else if (strcmp(cmd, "list_presets") == 0) {
        cJSON *root = cJSON_CreateObject();
        cJSON_AddBoolToObject(root, "ok", true);
        cJSON_AddNumberToObject(root, "active", preset_nvs_get_active_id());
        cJSON *arr = cJSON_AddArrayToObject(root, "presets");
        for (uint8_t i = 0; i < PRESET_MAX_COUNT; i++) {
            char name[24] = {0};
            preset_nvs_get_name(i, name, sizeof(name));
            cJSON *item = cJSON_CreateObject();
            cJSON_AddNumberToObject(item, "id", i);
            cJSON_AddStringToObject(item, "name", name);
            cJSON_AddItemToArray(arr, item);
        }
        resp = cJSON_PrintUnformatted(root);
        cJSON_Delete(root);
    } else if (strcmp(cmd, "get_screen") == 0) {
        uint8_t fb_copy[1024];
        oled_ui_copy_fb(fb_copy);
        char *hex = malloc(2049);
        if (!hex) {
            resp = make_err("oom");
        } else {
            static const char hx[] = "0123456789abcdef";
            for (int i = 0; i < 1024; i++) {
                hex[i * 2] = hx[(fb_copy[i] >> 4) & 0xF];
                hex[i * 2 + 1] = hx[fb_copy[i] & 0xF];
            }
            hex[2048] = '\0';
            cJSON *root = cJSON_CreateObject();
            cJSON_AddBoolToObject(root, "ok", true);
            cJSON_AddStringToObject(root, "fb", hex);
            resp = cJSON_PrintUnformatted(root);
            cJSON_Delete(root);
            free(hex);
        }
    } else if (strcmp(cmd, "key") == 0) {
        cJSON *k = cJSON_GetObjectItem(req, "k");
        if (cJSON_IsNumber(k)) {
            oled_ui_inject_key(k->valueint);
            resp = make_ok();
        } else {
            resp = make_err("missing_k");
        }
    } else if (strcmp(cmd, "flip") == 0) {
        cJSON *m = cJSON_GetObjectItem(req, "m");
        if (cJSON_IsNumber(m)) {
            oled_ui_set_flip(m->valueint);
            resp = make_ok();
        } else {
            resp = make_err("missing_m");
        }
    } else {
        resp = make_err("unknown_cmd");
    }

    cJSON_Delete(req);
    return resp;
}
