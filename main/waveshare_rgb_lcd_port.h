#ifndef _RGB_LCD_H_
#define _RGB_LCD_H_

#include <stdbool.h>
#include "esp_err.h"
#include "esp_log.h"

#include "driver/gpio.h"
#include "driver/i2c.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_lcd_touch_gt911.h"

// New LVGL port component (component manager)
#include "lvgl_port.h"

// LVGL itself (if you need types like lv_obj_t, lv_disp_t, etc.)
#include "lvgl.h"

// ---------------- I2C (Waveshare) ----------------
#define I2C_MASTER_SCL_IO           9
#define I2C_MASTER_SDA_IO           8
#define I2C_MASTER_NUM              0
#define I2C_MASTER_FREQ_HZ          400000
#define I2C_MASTER_TIMEOUT_MS       1000

// CH422G helper GPIO (your reset trick)
#define GPIO_INPUT_IO_4             4
#define GPIO_INPUT_PIN_SEL          (1ULL << GPIO_INPUT_IO_4)

// ---------------- LCD geometry ----------------
// IMPORTANT: esp_lvgl_port does NOT provide LVGL_PORT_H_RES / LVGL_PORT_V_RES.
// Put your real panel resolution here:
#define EXAMPLE_LCD_H_RES           800
#define EXAMPLE_LCD_V_RES           480

#if ESP_PANEL_USE_1024_600_LCD
    #define EXAMPLE_LCD_PIXEL_CLOCK_HZ  (21 * 1000 * 1000)
#else
    /* Lowered pixel clock to 12 MHz to improve BLE stability (reduces DMA contention / timing) */
    #define EXAMPLE_LCD_PIXEL_CLOCK_HZ  (12 * 1000 * 1000)
#endif

#define EXAMPLE_RGB_BIT_PER_PIXEL       16
#define EXAMPLE_RGB_DATA_WIDTH          16
#define EXAMPLE_RGB_BOUNCE_BUFFER_SIZE  (EXAMPLE_LCD_H_RES * CONFIG_EXAMPLE_LCD_RGB_BOUNCE_BUFFER_HEIGHT)

// RGB pins (your existing ones)
#define EXAMPLE_LCD_IO_RGB_DISP         (-1)             // -1 if not used
#define EXAMPLE_LCD_IO_RGB_VSYNC        (GPIO_NUM_3)
#define EXAMPLE_LCD_IO_RGB_HSYNC        (GPIO_NUM_46)
#define EXAMPLE_LCD_IO_RGB_DE           (GPIO_NUM_5)
#define EXAMPLE_LCD_IO_RGB_PCLK         (GPIO_NUM_7)
#define EXAMPLE_LCD_IO_RGB_DATA0        (GPIO_NUM_14)
#define EXAMPLE_LCD_IO_RGB_DATA1        (GPIO_NUM_38)
#define EXAMPLE_LCD_IO_RGB_DATA2        (GPIO_NUM_18)
#define EXAMPLE_LCD_IO_RGB_DATA3        (GPIO_NUM_17)
#define EXAMPLE_LCD_IO_RGB_DATA4        (GPIO_NUM_10)
#define EXAMPLE_LCD_IO_RGB_DATA5        (GPIO_NUM_39)
#define EXAMPLE_LCD_IO_RGB_DATA6        (GPIO_NUM_0)
#define EXAMPLE_LCD_IO_RGB_DATA7        (GPIO_NUM_45)
#define EXAMPLE_LCD_IO_RGB_DATA8        (GPIO_NUM_48)
#define EXAMPLE_LCD_IO_RGB_DATA9        (GPIO_NUM_47)
#define EXAMPLE_LCD_IO_RGB_DATA10       (GPIO_NUM_21)
#define EXAMPLE_LCD_IO_RGB_DATA11       (GPIO_NUM_1)
#define EXAMPLE_LCD_IO_RGB_DATA12       (GPIO_NUM_2)
#define EXAMPLE_LCD_IO_RGB_DATA13       (GPIO_NUM_42)
#define EXAMPLE_LCD_IO_RGB_DATA14       (GPIO_NUM_41)
#define EXAMPLE_LCD_IO_RGB_DATA15       (GPIO_NUM_40)

#define EXAMPLE_PIN_NUM_TOUCH_RST       (-1)
#define EXAMPLE_PIN_NUM_TOUCH_INT       (-1)

// Public API you use from main.c
esp_err_t waveshare_esp32_s3_rgb_lcd_init(void);

esp_err_t waveshare_rgb_lcd_bl_on(void);
esp_err_t waveshare_rgb_lcd_bl_off(void);

#endif // _RGB_LCD_H_
