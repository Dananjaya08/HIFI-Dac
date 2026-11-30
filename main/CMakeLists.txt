idf_build_get_property(target IDF_TARGET)

idf_component_register(
    SRCS "main.c" "usb_descriptors.c" "i2s_audio.c" "dsp_engine.c" "preset_nvs.c" "cdc_protocol.c" "oled_ui.c"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_i2s esp_driver_i2c esp_driver_gpio esp_hw_support esp_timer heap nvs_flash espressif__cjson espressif__tinyusb espressif__esp-dsp
)

# TinyUSB looks for tusb_config.h in include dirs and calls tud_descriptor_*_cb in main
idf_component_get_property(tusb_lib espressif__tinyusb COMPONENT_LIB)
target_include_directories(${tusb_lib} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(${tusb_lib} PUBLIC ${COMPONENT_LIB})
