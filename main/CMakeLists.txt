idf_component_register(
    SRCS
        "main.c"
        "bt_hid_kbd.c"
        "sd_config.c"
        "ch422g_driver.c"
        "waveshare_rgb_lcd_port.c"
        "lvgl_port.c"
        "snippets/snippets.c"
        "inter_20.c"
    INCLUDE_DIRS "."
    REQUIRES bt esp_hid fatfs
    PRIV_REQUIRES esp_app_format nvs_flash
)
idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
target_compile_options(${lvgl_lib} PRIVATE -Wno-format)


idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
target_compile_options(${lvgl_lib} PRIVATE -Wno-format)
