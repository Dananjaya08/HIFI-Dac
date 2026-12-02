#ifndef _TUSB_CONFIG_H_
#define _TUSB_CONFIG_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "usb_descriptors.h"
#include "esp_attr.h"

#ifndef BOARD_TUD_RHPORT
#define BOARD_TUD_RHPORT      0
#endif

#ifndef BOARD_TUD_MAX_SPEED
#define BOARD_TUD_MAX_SPEED   OPT_MODE_FULL_SPEED
#endif

// Common Configuration
#ifndef CFG_TUSB_MCU
#define CFG_TUSB_MCU          OPT_MCU_ESP32S3
#endif

#define CFG_TUSB_OS           OPT_OS_FREERTOS
#define CFG_TUSB_DEBUG        0

#define CFG_TUD_ENABLED       1
#define CFG_TUD_MAX_SPEED     BOARD_TUD_MAX_SPEED

#ifndef CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_SECTION DRAM_ATTR
#endif

#ifndef CFG_TUSB_MEM_ALIGN
#define CFG_TUSB_MEM_ALIGN    __attribute__ ((aligned(4)))
#endif

#define CFG_TUD_ENDPOINT0_SIZE    64

//------------- CLASS -------------//
#define CFG_TUD_AUDIO             1
#if CONFIG_USB_DAC_UAC_ONLY
#define CFG_TUD_CDC               0
#else
#define CFG_TUD_CDC               1
#endif
#define CFG_TUD_HID               0
#define CFG_TUD_MSC               0
#define CFG_TUD_MIDI              0
#define CFG_TUD_VENDOR            0

//------------- CDC -------------//
#define CFG_TUD_CDC_RX_BUFSIZE    512
#define CFG_TUD_CDC_TX_BUFSIZE    512
#define CFG_TUD_CDC_EP_BUFSIZE    64

//------------- AUDIO -------------//
#define CFG_TUD_AUDIO_FUNC_1_DESC_LEN                  TUD_AUDIO_SPEAKER_STEREO_ADAPTIVE_DESC_LEN
#define CFG_TUD_AUDIO_FUNC_1_MAX_SAMPLE_RATE           48000
#define CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX             2
#define CFG_TUD_AUDIO_FUNC_1_N_BYTES_PER_SAMPLE_RX     3
#define CFG_TUD_AUDIO_FUNC_1_RESOLUTION_RX             24
#define CFG_TUD_AUDIO_ENABLE_EP_OUT                    1
#define CFG_TUD_AUDIO_ENABLE_FEEDBACK_EP               0
#define CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX             TUD_AUDIO_EP_SIZE(CFG_TUD_AUDIO_FUNC_1_MAX_SAMPLE_RATE, CFG_TUD_AUDIO_FUNC_1_N_BYTES_PER_SAMPLE_RX, CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX)
#define CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ          (32 * CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX)
#define CFG_TUD_AUDIO_FUNC_1_CTRL_BUF_SZ               64

#ifdef __cplusplus
}
#endif

#endif /* _TUSB_CONFIG_H_ */
