/*
 * SPDX-FileCopyrightText: 2022 Espressif Systems
 *
 * SPDX-License-Identifier: CC0-1.0
 */

#include "waveshare_rgb_lcd_port.h"
#include "lvgl_port.h"   // local LVGL port (main/lvgl_port.c)

#define WAVESHARE_USE_GT911 1

static const char *TAG = "WS_RGB";

/*---------------------------------------------------------------
 * VSYNC callback → notify local LVGL port
 *-------------------------------------------------------------*/
IRAM_ATTR static bool rgb_lcd_on_vsync_event(
        esp_lcd_panel_handle_t panel,
        const esp_lcd_rgb_panel_event_data_t *edata,
        void *user_ctx)
{
    return lvgl_port_notify_rgb_vsync();
}

/*---------------------------------------------------------------
 * Backlight control
 *  - EXAMPLE_LCD_IO_RGB_DISP == -1 → no GPIO (Waveshare default)
 *-------------------------------------------------------------*/


esp_err_t waveshare_rgb_lcd_bl_on(void)
{
#if (EXAMPLE_LCD_IO_RGB_DISP < 0)
    return ESP_OK;   // no DISP pin on this board/config
#else
    const uint64_t mask = (1ULL << EXAMPLE_LCD_IO_RGB_DISP);

    gpio_config_t io_conf = {
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = mask,
        .pull_down_en = 0,
        .pull_up_en = 0,
    };
    ESP_ERROR_CHECK(gpio_config(&io_conf));
    gpio_set_level(EXAMPLE_LCD_IO_RGB_DISP, 1);
    return ESP_OK;
#endif
}

esp_err_t waveshare_rgb_lcd_bl_off(void)
{
#if (EXAMPLE_LCD_IO_RGB_DISP < 0)
    return ESP_OK;   // no DISP pin on this board/config
#else
    gpio_set_level(EXAMPLE_LCD_IO_RGB_DISP, 0);
    return ESP_OK;
#endif
}

#if WAVESHARE_USE_GT911
/*---------------------------------------------------------------
 * I2C init (idempotent)
 *-------------------------------------------------------------*/
static esp_err_t i2c_master_init(void)
{
    static bool initialized = false;
    if (initialized) return ESP_OK;

    i2c_config_t i2c_conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = I2C_MASTER_SDA_IO,
        .scl_io_num = I2C_MASTER_SCL_IO,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = I2C_MASTER_FREQ_HZ,
    };

    ESP_ERROR_CHECK(i2c_param_config(I2C_MASTER_NUM, &i2c_conf));
    ESP_ERROR_CHECK(i2c_driver_install(I2C_MASTER_NUM, i2c_conf.mode, 0, 0, 0));

    initialized = true;
    return ESP_OK;
}

/*---------------------------------------------------------------
 * CH422G GPIO used by Waveshare reset sequence
 *-------------------------------------------------------------*/
static void gpio_init_ch422g_pin(void)
{
    gpio_config_t io_conf = {
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = GPIO_INPUT_PIN_SEL,
    };
    ESP_ERROR_CHECK(gpio_config(&io_conf));
}

/*---------------------------------------------------------------
 * Touch reset (Waveshare-specific)
 *-------------------------------------------------------------*/
static void waveshare_esp32_s3_touch_reset(void)
{
    uint8_t write_buf;

    write_buf = 0x01;
    i2c_master_write_to_device(I2C_MASTER_NUM, 0x24,
                               &write_buf, 1,
                               I2C_MASTER_TIMEOUT_MS / portTICK_PERIOD_MS);

    write_buf = 0x2C;
    i2c_master_write_to_device(I2C_MASTER_NUM, 0x38,
                               &write_buf, 1,
                               I2C_MASTER_TIMEOUT_MS / portTICK_PERIOD_MS);

    esp_rom_delay_us(100000);
    gpio_set_level(GPIO_INPUT_IO_4, 0);
    esp_rom_delay_us(100000);

    write_buf = 0x2E;
    i2c_master_write_to_device(I2C_MASTER_NUM, 0x38,
                               &write_buf, 1,
                               I2C_MASTER_TIMEOUT_MS / portTICK_PERIOD_MS);

    esp_rom_delay_us(200000);
}
#endif /* WAVESHARE_USE_GT911 */

/*---------------------------------------------------------------
 * Main LCD + LVGL + Touch init
 *-------------------------------------------------------------*/
esp_err_t waveshare_esp32_s3_rgb_lcd_init(void)
{
    ESP_LOGI(TAG, "Install RGB LCD panel driver");

    esp_lcd_panel_handle_t panel_handle = NULL;
    esp_lcd_touch_handle_t tp_handle = NULL;

    esp_lcd_rgb_panel_config_t panel_config = {
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .timings = {
            .pclk_hz = EXAMPLE_LCD_PIXEL_CLOCK_HZ,
            .h_res = EXAMPLE_LCD_H_RES,
            .v_res = EXAMPLE_LCD_V_RES,
#if ESP_PANEL_USE_1024_600_LCD
            .hsync_back_porch = 145,
            .hsync_front_porch = 170,
            .hsync_pulse_width = 30,
            .vsync_back_porch = 23,
            .vsync_front_porch = 12,
            .vsync_pulse_width = 2,
#else
            .hsync_pulse_width = 4,
            .hsync_back_porch = 8,
            .hsync_front_porch = 8,
            .vsync_pulse_width = 4,
            .vsync_back_porch = 8,
            .vsync_front_porch = 8,
#endif
            .flags = {
                .pclk_active_neg = 1,
            },
        },
        .data_width = EXAMPLE_RGB_DATA_WIDTH,
        .bits_per_pixel = EXAMPLE_RGB_BIT_PER_PIXEL,
        .num_fbs = LVGL_PORT_LCD_RGB_BUFFER_NUMS,
        .bounce_buffer_size_px = EXAMPLE_RGB_BOUNCE_BUFFER_SIZE,
        .sram_trans_align = 4,
        .psram_trans_align = 64,
        .hsync_gpio_num = EXAMPLE_LCD_IO_RGB_HSYNC,
        .vsync_gpio_num = EXAMPLE_LCD_IO_RGB_VSYNC,
        .de_gpio_num = EXAMPLE_LCD_IO_RGB_DE,
        .pclk_gpio_num = EXAMPLE_LCD_IO_RGB_PCLK,
        .disp_gpio_num = EXAMPLE_LCD_IO_RGB_DISP,
        .data_gpio_nums = {
            EXAMPLE_LCD_IO_RGB_DATA0,
            EXAMPLE_LCD_IO_RGB_DATA1,
            EXAMPLE_LCD_IO_RGB_DATA2,
            EXAMPLE_LCD_IO_RGB_DATA3,
            EXAMPLE_LCD_IO_RGB_DATA4,
            EXAMPLE_LCD_IO_RGB_DATA5,
            EXAMPLE_LCD_IO_RGB_DATA6,
            EXAMPLE_LCD_IO_RGB_DATA7,
            EXAMPLE_LCD_IO_RGB_DATA8,
            EXAMPLE_LCD_IO_RGB_DATA9,
            EXAMPLE_LCD_IO_RGB_DATA10,
            EXAMPLE_LCD_IO_RGB_DATA11,
            EXAMPLE_LCD_IO_RGB_DATA12,
            EXAMPLE_LCD_IO_RGB_DATA13,
            EXAMPLE_LCD_IO_RGB_DATA14,
            EXAMPLE_LCD_IO_RGB_DATA15,
        },
        .flags = {
            .fb_in_psram = 1,
        },
    };

    ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&panel_config, &panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel_handle));

    ESP_ERROR_CHECK(waveshare_rgb_lcd_bl_on());

#if WAVESHARE_USE_GT911
    ESP_LOGI(TAG, "Init GT911 touch");

    ESP_ERROR_CHECK(i2c_master_init());
    gpio_init_ch422g_pin();
    waveshare_esp32_s3_touch_reset();

    esp_lcd_panel_io_handle_t tp_io_handle = NULL;
    const esp_lcd_panel_io_i2c_config_t tp_io_config =
        ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();

    ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(
        (esp_lcd_i2c_bus_handle_t)I2C_MASTER_NUM,
        &tp_io_config,
        &tp_io_handle));

    esp_lcd_touch_io_gt911_config_t gt911_io_cfg = {
        .dev_addr = 0x14,
    };

    const esp_lcd_touch_config_t tp_cfg = {
        .x_max = EXAMPLE_LCD_H_RES,
        .y_max = EXAMPLE_LCD_V_RES,
        .rst_gpio_num = EXAMPLE_PIN_NUM_TOUCH_RST,
        .int_gpio_num = EXAMPLE_PIN_NUM_TOUCH_INT,
        .levels = {
            .reset = 0,
            .interrupt = 0,
        },
        .flags = {
            .swap_xy = 0,
            .mirror_x = 0,
            .mirror_y = 0,
        },
        .driver_data = &gt911_io_cfg,
    };

    ESP_ERROR_CHECK(
        esp_lcd_touch_new_i2c_gt911(tp_io_handle, &tp_cfg, &tp_handle));
#endif

    /* Local LVGL port init */
    ESP_ERROR_CHECK(lvgl_port_init(panel_handle, tp_handle));

    /* Register VSYNC callback */
    esp_lcd_rgb_panel_event_callbacks_t cbs = {
#if EXAMPLE_RGB_BOUNCE_BUFFER_SIZE > 0
        .on_bounce_frame_finish = rgb_lcd_on_vsync_event,
#else
        .on_vsync = rgb_lcd_on_vsync_event,
#endif
    };
    ESP_ERROR_CHECK(
        esp_lcd_rgb_panel_register_event_callbacks(panel_handle, &cbs, NULL));

    return ESP_OK;
}