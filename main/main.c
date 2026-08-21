/**
 * @file main.c
 * @brief Main application for ESP32-S3 BLE HID Keyboard with LVGL UI
 *
 * Single-page 5x4 layout (20 macro buttons) occupying full 800x480 resolution.
 * Hardware: Waveshare ESP32-S3 with RGB LCD and GT911 touch
 */

#include <inttypes.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_system.h"
#include "esp_app_desc.h"
#include "nvs_flash.h"

#include "lvgl.h"
#include "lvgl_port.h"

#include "bt_hid_kbd.h"
#include "sd_config.h"
#include "ch422g_driver.h"

static const char *TAG = "macro_deck";

/* External font declarations */
extern lv_font_t inter_20;  // Inter font with Lithuanian support

/* External function from waveshare_rgb_lcd_port.c */
esp_err_t waveshare_esp32_s3_rgb_lcd_init(void);

#define SD_MOSI_PIN 11
#define SD_MISO_PIN 13
#define SD_CLK_PIN  12
#define SD_CS_PIN   5
#define SD_MOUNT_POINT "/sdcard"

#define GRID_ROWS 5
#define GRID_COLS 4
#define BT_INDICATOR_SZ 16

static snippet_config_t snippet_config;
static lv_obj_t *main_container = NULL;
static lv_obj_t *button_grid[GRID_ROWS][GRID_COLS];
static lv_obj_t *bt_indicator = NULL;

sd_spi_config_t sd_config = {
    .mosi = SD_MOSI_PIN,
    .miso = SD_MISO_PIN,
    .clk = SD_CLK_PIN,
    .cs = SD_CS_PIN
};

/* Double-tap & Long-press detection */
static uint32_t last_tap_time[GRID_ROWS][GRID_COLS] = {0};
static lv_timer_t *pending_tap_timers[GRID_ROWS][GRID_COLS] = {NULL};
static uint32_t press_start_time[GRID_ROWS][GRID_COLS] = {0};
static bool is_long_press_triggered[GRID_ROWS][GRID_COLS] = {false};
#define DOUBLE_TAP_MS 400
#define LONG_PRESS_MS 500

/* Screen sleep state */
static uint32_t last_activity_time = 0;
static bool screen_is_sleeping = false;

typedef struct {
    uint8_t row;
    uint8_t col;
} pending_tap_data_t;

/**
 * @brief Timer callback for delayed single-tap
 */
static void single_tap_timer_cb(lv_timer_t *timer)
{
    pending_tap_data_t *data = (pending_tap_data_t *)timer->user_data;

    // Single page mode always uses page 0
    const ButtonConfig *btn_cfg = snippet_config_get_button(&snippet_config, 0, data->row, data->col);
    if (btn_cfg && btn_cfg->snippet[0]) {
        ESP_LOGI(TAG, "Single-tap: btn[%d,%d] snippet='%s'", data->row, data->col, btn_cfg->snippet);
        bt_hid_kbd_type_text(btn_cfg->snippet);
    }

    pending_tap_timers[data->row][data->col] = NULL;
    free(data);
    lv_timer_del(timer);
}

/**
 * @brief Update Bluetooth status indicator color
 */
static void bt_indicator_update_cb(lv_timer_t *timer)
{
    (void)timer;
    if (bt_indicator == NULL) return;

    bool connected = bt_hid_kbd_is_connected();
    if (connected) {
        lv_obj_set_style_bg_color(bt_indicator, lv_color_hex(0x00FF00), 0);  // Green
    } else {
        lv_obj_set_style_bg_color(bt_indicator, lv_color_hex(0xFF0000), 0);  // Red
    }
}

/**
 * @brief Button snippet touch event handler
 */
static void btn_snippet_clicked(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    uint8_t row = (uint8_t)((uintptr_t)lv_event_get_user_data(e) >> 8);
    uint8_t col = (uint8_t)((uintptr_t)lv_event_get_user_data(e) & 0xFF);

    if (!bt_hid_kbd_is_connected()) {
        if (code == LV_EVENT_CLICKED) {
            ESP_LOGW(TAG, "Bluetooth not connected");
        }
        return;
    }

    const ButtonConfig *btn_cfg = snippet_config_get_button(&snippet_config, 0, row, col);
    if (!btn_cfg || btn_cfg->label[0] == '\0') {
        return;
    }

    uint32_t now = xTaskGetTickCount() * portTICK_PERIOD_MS;

    if (snippet_config.secondary_action_mode == SECONDARY_ACTION_LONG_PRESS) {
        if (code == LV_EVENT_PRESSED) {
            press_start_time[row][col] = now;
            is_long_press_triggered[row][col] = false;
        }
        else if (code == LV_EVENT_PRESSING) {
            uint32_t press_duration = now - press_start_time[row][col];
            if (!is_long_press_triggered[row][col] && press_duration >= LONG_PRESS_MS) {
                is_long_press_triggered[row][col] = true;
            }
        }
        else if (code == LV_EVENT_RELEASED) {
            if (is_long_press_triggered[row][col]) {
                const char *snippet = btn_cfg->double_tap_snippet[0] ? btn_cfg->double_tap_snippet : btn_cfg->snippet;
                bt_hid_kbd_type_text(snippet);
            } else {
                bt_hid_kbd_type_text(btn_cfg->snippet);
            }
            press_start_time[row][col] = 0;
            is_long_press_triggered[row][col] = false;
        }
    }
    else {
        if (code != LV_EVENT_CLICKED) return;

        uint32_t time_since_last = now - last_tap_time[row][col];

        if (pending_tap_timers[row][col] != NULL && time_since_last < DOUBLE_TAP_MS) {
            lv_timer_del(pending_tap_timers[row][col]);
            pending_tap_timers[row][col] = NULL;
            last_tap_time[row][col] = 0;

            const char *snippet = btn_cfg->double_tap_snippet[0] ? btn_cfg->double_tap_snippet : btn_cfg->snippet;
            bt_hid_kbd_type_text(snippet);
        } else {
            last_tap_time[row][col] = now;

            if (pending_tap_timers[row][col] != NULL) {
                lv_timer_del(pending_tap_timers[row][col]);
            }

            pending_tap_data_t *data = malloc(sizeof(pending_tap_data_t));
            data->row = row;
            data->col = col;

            pending_tap_timers[row][col] = lv_timer_create(single_tap_timer_cb, DOUBLE_TAP_MS, data);
            lv_timer_set_repeat_count(pending_tap_timers[row][col], 1);
        }
    }
}

static void update_activity(void)
{
    last_activity_time = xTaskGetTickCount() * portTICK_PERIOD_MS;
}

static void screen_sleep(void)
{
    if (screen_is_sleeping || !main_container) return;
    lv_obj_add_flag(main_container, LV_OBJ_FLAG_HIDDEN);
    screen_is_sleeping = true;
}

static void screen_wake(void)
{
    if (!screen_is_sleeping || !main_container) return;
    lv_obj_clear_flag(main_container, LV_OBJ_FLAG_HIDDEN);
    screen_is_sleeping = false;
    update_activity();
}

static void screen_touch_event(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        if (screen_is_sleeping) {
            screen_wake();
        } else {
            update_activity();
        }
    }
}

/**
 * @brief Create Single 5x4 Grid UI
 */
static void ui_create_once_cb(lv_timer_t *t)
{
    (void)t;

    lv_obj_t *scr = lv_scr_act();
    uint32_t bg_color = snippet_config.bg_color ? snippet_config.bg_color : 0x1F232A;
    lv_obj_set_style_bg_color(scr, lv_color_hex(bg_color), 0);

    /* Main Container spanning full 800x480 resolution */
    main_container = lv_obj_create(scr);
    lv_obj_set_size(main_container, LVGL_PORT_H_RES, LVGL_PORT_V_RES);
    lv_obj_set_pos(main_container, 0, 0);
    lv_obj_set_style_bg_color(main_container, lv_color_hex(bg_color), 0);
    lv_obj_set_style_border_width(main_container, 0, 0);
    lv_obj_set_style_pad_all(main_container, 6, 0);
    lv_obj_set_style_pad_row(main_container, 6, 0);
    lv_obj_set_style_pad_column(main_container, 6, 0);
    lv_obj_clear_flag(main_container, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_add_event_cb(scr, screen_touch_event, LV_EVENT_PRESSED, NULL);
    update_activity();

    /* 5 Rows x 4 Columns Grid Template */
    lv_obj_set_layout(main_container, LV_LAYOUT_GRID);
    static lv_coord_t col_dsc[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    static lv_coord_t row_dsc[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    lv_obj_set_grid_dsc_array(main_container, col_dsc, row_dsc);

    ESP_LOGI(TAG, "Building 5x4 Single-Page Button Grid...");

    for (int row = 0; row < GRID_ROWS; row++) {
        for (int col = 0; col < GRID_COLS; col++) {
            lv_obj_t *btn = lv_btn_create(main_container);
            lv_obj_set_grid_cell(btn, LV_GRID_ALIGN_STRETCH, col, 1,
                                     LV_GRID_ALIGN_STRETCH, row, 1);

            const ButtonConfig *btn_cfg = snippet_config_get_button(&snippet_config, 0, row, col);

            uint32_t button_bg_color = btn_cfg && btn_cfg->bg_color ?
                                       btn_cfg->bg_color :
                                       snippet_config_get_theme_color(&snippet_config, row);

            uint32_t button_text_color = btn_cfg && btn_cfg->text_color ?
                                         btn_cfg->text_color :
                                         snippet_config_get_auto_text_color(button_bg_color);

            lv_obj_set_style_bg_color(btn, lv_color_hex(button_bg_color), 0);
            lv_obj_set_style_bg_color(btn, lv_color_hex(button_bg_color), LV_STATE_PRESSED);
            lv_obj_set_style_shadow_width(btn, 0, 0);
            lv_obj_set_style_border_width(btn, 2, 0);
            lv_obj_set_style_border_color(btn, lv_color_hex(0x444444), 0);
            lv_obj_set_style_radius(btn, 8, 0);
            lv_obj_clear_flag(btn, LV_OBJ_FLAG_PRESS_LOCK);

            lv_obj_t *label = lv_label_create(btn);
            lv_obj_set_style_text_font(label, &inter_20, 0);
            lv_obj_set_style_text_color(label, lv_color_hex(button_text_color), 0);

            if (btn_cfg && btn_cfg->label[0]) {
                lv_label_set_text(label, btn_cfg->label);
            } else {
                lv_label_set_text(label, "");
            }
            lv_obj_center(label);

            button_grid[row][col] = btn;

            uint16_t user_data = (row << 8) | col;
            lv_obj_add_event_cb(btn, btn_snippet_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)user_data);
            lv_obj_add_event_cb(btn, btn_snippet_clicked, LV_EVENT_PRESSED, (void *)(uintptr_t)user_data);
            lv_obj_add_event_cb(btn, btn_snippet_clicked, LV_EVENT_PRESSING, (void *)(uintptr_t)user_data);
            lv_obj_add_event_cb(btn, btn_snippet_clicked, LV_EVENT_RELEASED, (void *)(uintptr_t)user_data);
        }
    }

    /* Floating Bluetooth Status Indicator (Top-Right Corner Overlay) */
    bt_indicator = lv_obj_create(main_container);
    lv_obj_set_size(bt_indicator, BT_INDICATOR_SZ, BT_INDICATOR_SZ);
    lv_obj_set_style_radius(bt_indicator, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(bt_indicator, 2, 0);
    lv_obj_set_style_border_color(bt_indicator, lv_color_white(), 0);
    lv_obj_align(bt_indicator, LV_ALIGN_TOP_RIGHT, -10, 10);

    if (bt_hid_kbd_is_connected()) {
        lv_obj_set_style_bg_color(bt_indicator, lv_color_hex(0x00FF00), 0);
    } else {
        lv_obj_set_style_bg_color(bt_indicator, lv_color_hex(0xFF0000), 0);
    }

    lv_timer_create(bt_indicator_update_cb, 1000, NULL);
    lv_timer_del(t);
}

static void sleep_monitor_task(void *pvParameters) {
    (void)pvParameters;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        if (snippet_config.sleep_timeout == 0 || screen_is_sleeping) continue;

        uint32_t now = xTaskGetTickCount() * portTICK_PERIOD_MS;
        if ((now - last_activity_time) >= (snippet_config.sleep_timeout * 60 * 1000)) {
            screen_sleep();
        }
    }
}

void app_main(void)
{
    esp_log_level_set("boot", ESP_LOG_WARN);
    esp_log_level_set("i2c", ESP_LOG_ERROR);

    const esp_app_desc_t *app = esp_app_get_description();
    ESP_LOGI(TAG, "Macro Deck 5x4 | APP=%s IDF=%s", app->project_name, esp_get_idf_version());

    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(ch422g_init_sd_routing());

    if (snippet_config_init(&snippet_config, &sd_config, SD_MOUNT_POINT)) {
        ESP_LOGI(TAG, "SD card loaded successfully");
    } else {
        ESP_LOGW(TAG, "SD card missing or invalid, using fallback snippets");
    }

    xTaskCreatePinnedToCore(sleep_monitor_task, "sleep_monitor", 2048, NULL, 1, NULL, 0);

    ESP_ERROR_CHECK(bt_hid_kbd_init());
    ESP_ERROR_CHECK(waveshare_esp32_s3_rgb_lcd_init());
    vTaskDelay(pdMS_TO_TICKS(800));

    while (!lvgl_port_lock(0)) vTaskDelay(pdMS_TO_TICKS(50));
    lv_timer_create(ui_create_once_cb, 200, NULL);
    lvgl_port_unlock();

    while (1) vTaskDelay(pdMS_TO_TICKS(1000));
}
