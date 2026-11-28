#pragma once

#include <stdint.h>
#include <stdbool.h>

#define OLED_I2C_SDA    8
#define OLED_I2C_SCL    9
#define OLED_I2C_ADDR   0x3C

#define KEY_PIN_UP      5
#define KEY_PIN_DOWN    4
#define KEY_PIN_OK      6
#define KEY_PIN_BACK    7

typedef struct {
    uint32_t (*get_sample_rate)(void);
    bool (*is_streaming)(void);
    float (*get_vol_db)(void);
    int (*get_mute)(void);
} ui_callbacks_t;

void oled_ui_start(const ui_callbacks_t *cbs);
void oled_ui_copy_fb(uint8_t out_fb[1024]);
void oled_ui_inject_key(int key_code); // 1=UP, 2=DOWN, 3=OK, 4=BACK
void oled_ui_set_flip(int mode);       // 0=A1/C8, 1=A0/C0, 2=A1/C0, 3=A0/C8
