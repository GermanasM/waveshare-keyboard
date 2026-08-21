/**
 * @file main.c
 * @brief Main application for ESP32-S3 BLE HID Keyboard with LVGL UI
 *
 * Features:
 * - 5x4 grid of snippet buttons (20 buttons per page, 4 pages total)
 * - SD card configuration for snippet loading
 * - BLE HID keyboard over Bluetooth
 * - Touch-based UI with LVGL
 * - Dual-core architecture:
 *   CPU0: BLE + SD card I/O
 *   CPU1: LVGL graphics + touch input
 * - Bluetooth connection indicator (green=connected, red=disconnected)
 * - Double-tap or long-press (configurable) support for alternate snippets
 * - Page navigation with direct selection buttons (1-4)
 *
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

static const char *TAG = "ui16";

/* External font declarations */
extern lv_font_t inter_20;  // Inter font with Lithuanian character support (LVGL 8.x compatible)

/* External function from waveshare_rgb_lcd_port.c */
esp_err_t waveshare_esp32_s3_rgb_lcd_init(void);

/**
 * SD card SPI pin configuration
 * Connects to SD card slot on Waveshare board
 */
#define SD_MOSI_PIN 11
#define SD_MISO_PIN 13
#define SD_CLK_PIN  12
#define SD_CS_PIN   5
#define SD_MOUNT_POINT "/sdcard"

/**
 * Global state
 * - snippet_config: Loaded snippet configuration from SD card (or defaults)
 * - current_page: Currently displayed page (0-3)
 * - button_grid: Array of button objects for quick access
 * - sd_config: SD card SPI configuration (needed for reload)
 */
static snippet_config_t snippet_config;
static uint8_t current_page = 0;
static lv_obj_t *main_container = NULL;      // Main UI container
static lv_obj_t *button_grid[5][4];  // 5x4 grid of snippet buttons
static lv_obj_t *page_nav_buttons[4];  // Page navigation buttons (1-4)
static lv_obj_t *bt_indicator = NULL;  // Bluetooth connection status indicator

#define UI_NAV_HEIGHT       ((LVGL_PORT_V_RES * 3) / 16)  // 90px for 480, 112px for 600
#define UI_GRID_HEIGHT      (LVGL_PORT_V_RES - UI_NAV_HEIGHT)
#define UI_NAV_BUTTON_W     (LVGL_PORT_H_RES / 10)
#define UI_NAV_BUTTON_H     (UI_NAV_HEIGHT / 2)
#define UI_BT_INDICATOR_SZ  20

/* SD card configuration - global so reload button can access it */
sd_spi_config_t sd_config = {
    .mosi = SD_MOSI_PIN,
    .miso = SD_MISO_PIN,
    .clk = SD_CLK_PIN,
    .cs = SD_CS_PIN
};

/**
 * Double-tap and long-press detection
 * Tracks last tap time for each button to detect double-taps
 * Timeout: 400ms between taps for double-tap
 * Long-press threshold: 500ms
 */
static uint32_t last_tap_time[5][4] = {0};
static lv_timer_t *pending_tap_timers[5][4] = {NULL};
static uint32_t press_start_time[5][4] = {0};
static bool is_long_press_triggered[5][4] = {false};
#define DOUBLE_TAP_MS 400
#define LONG_PRESS_MS 500

/* Forward declarations - none needed */

/**
 * Screen sleep state
 * Tracks inactivity and manages screen blanking
 */
static uint32_t last_activity_time = 0;
static bool screen_is_sleeping = false;

/**
 * Structure to pass button info to delayed single-tap timer
 */
typedef struct {
    uint8_t page;
    uint8_t row;
    uint8_t col;
} pending_tap_data_t;

/**
 * @brief Timer callback for delayed single-tap
 *
 * Called after 400ms if no second tap detected.
 * Sends the single-tap snippet.
 */
static void single_tap_timer_cb(lv_timer_t *timer)
{
    pending_tap_data_t *data = (pending_tap_data_t *)timer->user_data;

    // Get button configuration
    const ButtonConfig *btn_cfg = snippet_config_get_button(&snippet_config, data->page, data->row, data->col);
    if (btn_cfg && btn_cfg->snippet[0]) {
        ESP_LOGI(TAG, "Single-tap confirmed: page=%d btn[%d,%d] snippet='%s'",
                 data->page, data->row, data->col, btn_cfg->snippet);
        bt_hid_kbd_type_text(btn_cfg->snippet);
    }

    // Clean up
    pending_tap_timers[data->row][data->col] = NULL;
    free(data);
    lv_timer_del(timer);
}

/**
 * @brief Timer callback to update Bluetooth connection indicator
 *
 * Checks BT connection status every second and updates indicator color:
 * - Green: Connected to host device
 * - Red: Disconnected or not paired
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
 * @brief Button event handler with support for double-tap and long-press
 *
 * Supports two modes based on configuration:
 * - DOUBLE_TAP: Secondary action on second tap within 400ms
 * - LONG_PRESS: Secondary action when button held for 500ms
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

    const ButtonConfig *btn_cfg = snippet_config_get_button(&snippet_config, current_page, row, col);
    if (!btn_cfg || btn_cfg->label[0] == '\0') {
        return;
    }

    uint32_t now = xTaskGetTickCount() * portTICK_PERIOD_MS;

    // LONG-PRESS MODE
    if (snippet_config.secondary_action_mode == SECONDARY_ACTION_LONG_PRESS) {
        if (code == LV_EVENT_PRESSED) {
            // Button pressed - start tracking press time
            press_start_time[row][col] = now;
            is_long_press_triggered[row][col] = false;
        }
        else if (code == LV_EVENT_PRESSING) {
            // Check if long press threshold reached (just mark it, don't send yet)
            uint32_t press_duration = now - press_start_time[row][col];
            if (!is_long_press_triggered[row][col] && press_duration >= LONG_PRESS_MS) {
                // LONG-PRESS detected! Mark flag but wait for release to send
                is_long_press_triggered[row][col] = true;
                ESP_LOGI(TAG, "Long-press detected: page=%d btn[%d,%d] (will send on release)", current_page, row, col);
            }
        }
        else if (code == LV_EVENT_RELEASED) {
            // Button released - now send the appropriate action (only on RELEASED, not CLICKED to avoid duplicates)
            if (is_long_press_triggered[row][col]) {
                // Was a long-press - send secondary action
                const char *snippet = btn_cfg->double_tap_snippet[0] ? btn_cfg->double_tap_snippet : btn_cfg->snippet;
                ESP_LOGI(TAG, "Long-press action: page=%d btn[%d,%d] snippet='%s'", current_page, row, col, snippet);
                bt_hid_kbd_type_text(snippet);
            } else {
                // Was a short-press - send primary action
                ESP_LOGI(TAG, "Short-press: page=%d btn[%d,%d] snippet='%s'", current_page, row, col, btn_cfg->snippet);
                bt_hid_kbd_type_text(btn_cfg->snippet);
            }
            press_start_time[row][col] = 0;
            is_long_press_triggered[row][col] = false;
        }
    }
    // DOUBLE-TAP MODE (original behavior)
    else {
        if (code != LV_EVENT_CLICKED) {
            return;
        }

        uint32_t time_since_last = now - last_tap_time[row][col];

        // Check if this is the second tap of a double-tap
        if (pending_tap_timers[row][col] != NULL && time_since_last < DOUBLE_TAP_MS) {
            // DOUBLE-TAP detected!
            // Cancel the pending single-tap timer
            lv_timer_del(pending_tap_timers[row][col]);
            pending_tap_timers[row][col] = NULL;
            last_tap_time[row][col] = 0;

            // Send double-tap snippet immediately
            const char *snippet = btn_cfg->double_tap_snippet[0] ? btn_cfg->double_tap_snippet : btn_cfg->snippet;
            ESP_LOGI(TAG, "Double-tap: page=%d btn[%d,%d] snippet='%s'", current_page, row, col, snippet);
            bt_hid_kbd_type_text(snippet);
        } else {
            // This is a FIRST tap - start timer for delayed single-tap
            last_tap_time[row][col] = now;

            // Cancel any existing timer for this button
            if (pending_tap_timers[row][col] != NULL) {
                lv_timer_del(pending_tap_timers[row][col]);
            }

            // Create data for timer callback
            pending_tap_data_t *data = malloc(sizeof(pending_tap_data_t));
            data->page = current_page;
            data->row = row;
            data->col = col;

            // Create one-shot timer to send single-tap after delay
            pending_tap_timers[row][col] = lv_timer_create(single_tap_timer_cb, DOUBLE_TAP_MS, data);
            lv_timer_set_repeat_count(pending_tap_timers[row][col], 1);
        }
    }
}

/**
 * @brief Direct page selection button click handler
 *
 * Navigates directly to the selected page (0-3).
 * Updates all button labels.
 *
 * @param e LVGL event object with page number in user_data
 */
static void btn_page_select_clicked(lv_event_t *e)
{
    uint8_t new_page = (uint8_t)(uintptr_t)lv_event_get_user_data(e);

    if (new_page == current_page) {
        return;  // Already on this page
    }

    uint8_t old_page = current_page;
    current_page = new_page;
    ESP_LOGI(TAG, "Switched to page: %d", current_page);

    /* Update all button labels AND colors for the new page */
    for (int row = 0; row < 5; row++) {
        for (int col = 0; col < 4; col++) {
            const ButtonConfig *btn_cfg = snippet_config_get_button(&snippet_config, current_page, row, col);
            lv_obj_t *btn = button_grid[row][col];
            lv_obj_t *label = lv_obj_get_child(btn, 0);

            /* Update label text */
            if (btn_cfg && btn_cfg->label[0]) {
                lv_label_set_text(label, btn_cfg->label);
            } else {
                lv_label_set_text(label, "");  // Empty button
            }

            /* Update button colors (may be different per page) */
            uint32_t button_bg_color = btn_cfg && btn_cfg->bg_color ?
                                       btn_cfg->bg_color :
                                       snippet_config_get_theme_color(&snippet_config, row);

            uint32_t button_text_color = btn_cfg && btn_cfg->text_color ?
                                         btn_cfg->text_color :
                                         snippet_config_get_auto_text_color(button_bg_color);

            lv_obj_set_style_bg_color(btn, lv_color_hex(button_bg_color), 0);
            lv_obj_set_style_bg_color(btn, lv_color_hex(button_bg_color), LV_STATE_PRESSED);
            lv_obj_set_style_text_color(label, lv_color_hex(button_text_color), 0);
        }
    }

    /* Update navigation button colors to highlight active page */
    uint32_t nav_active = snippet_config.nav_active_color ? snippet_config.nav_active_color : 0x2196F3;
    uint32_t nav_inactive = snippet_config.nav_inactive_color ? snippet_config.nav_inactive_color : 0xBBBBBB;

    /* Update old page button to inactive */
    if (old_page < MAX_PAGES && page_nav_buttons[old_page]) {
        lv_obj_t *old_btn = page_nav_buttons[old_page];
        lv_obj_t *old_label = lv_obj_get_child(old_btn, 0);
        uint32_t inactive_text = snippet_config_get_auto_text_color(nav_inactive);

        lv_obj_set_style_bg_color(old_btn, lv_color_hex(nav_inactive), 0);
        lv_obj_set_style_text_color(old_label, lv_color_hex(inactive_text), 0);
    }

    /* Update new page button to active */
    if (new_page < MAX_PAGES && page_nav_buttons[new_page]) {
        lv_obj_t *new_btn = page_nav_buttons[new_page];
        lv_obj_t *new_label = lv_obj_get_child(new_btn, 0);
        uint32_t active_text = snippet_config_get_auto_text_color(nav_active);

        lv_obj_set_style_bg_color(new_btn, lv_color_hex(nav_active), 0);
        lv_obj_set_style_text_color(new_label, lv_color_hex(active_text), 0);
    }
}

/**
 * @brief Update last activity time (reset sleep timer)
 */
static void update_activity(void)
{
    last_activity_time = xTaskGetTickCount() * portTICK_PERIOD_MS;
}

/**
 * @brief Put screen to sleep (blank display)
 */
static void screen_sleep(void)
{
    if (screen_is_sleeping || !main_container) {
        return;
    }

    ESP_LOGI(TAG, "Screen going to sleep due to inactivity");
    lv_obj_add_flag(main_container, LV_OBJ_FLAG_HIDDEN);
    screen_is_sleeping = true;
}

/**
 * @brief Wake screen from sleep
 */
static void screen_wake(void)
{
    if (!screen_is_sleeping || !main_container) {
        return;
    }

    ESP_LOGI(TAG, "Screen waking up from sleep");
    lv_obj_clear_flag(main_container, LV_OBJ_FLAG_HIDDEN);
    screen_is_sleeping = false;
    update_activity();
}

/**
 * @brief Global touch event handler for wake-up
 */
static void screen_touch_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);

    if (code == LV_EVENT_PRESSED) {
        if (screen_is_sleeping) {
            // Wake up on touch (but don't process the touch event further)
            screen_wake();
        } else {
            // Update activity time on any touch when awake
            update_activity();
        }
    }
}

/**
 * @brief Create main UI (one-time LVGL timer callback)
 *
 * Builds the complete UI layout:
 * - 5x4 grid of snippet buttons spanning most of screen height
 * - Larger navigation buttons (1-4) at bottom with better spacing
 *
 * Called once from LVGL task context, then deletes itself.
 *
 * @param t LVGL timer object (will be deleted after UI creation)
 */
static void ui_create_once_cb(lv_timer_t *t)
{
    (void)t;

    lv_obj_t *scr = lv_scr_act();

    /* Set screen background using config */
    uint32_t bg_color = snippet_config.bg_color ? snippet_config.bg_color : 0xF0F0F0;
    lv_obj_set_style_bg_color(scr, lv_color_hex(bg_color), 0);

    /* Create main container for all UI elements (for brightness control) */
    main_container = lv_obj_create(scr);
    lv_obj_set_size(main_container, LVGL_PORT_H_RES, LVGL_PORT_V_RES);
    lv_obj_set_pos(main_container, 0, 0);
    lv_obj_set_style_bg_color(main_container, lv_color_hex(bg_color), 0);  // Match screen background
    lv_obj_set_style_border_width(main_container, 0, 0);
    lv_obj_clear_flag(main_container, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_clip_corner(main_container, false, 0);  // Don't clip children
    lv_obj_set_style_pad_all(main_container, 0, 0);  // No padding to avoid clipping

    /* Add global touch event handler for sleep/wake functionality */
    lv_obj_add_event_cb(scr, screen_touch_event, LV_EVENT_PRESSED, NULL);

    /* Initialize activity timer */
    update_activity();

    /* Note: Brightness setting is saved but not visually applied (RGB LCD has no backlight control) */
    ESP_LOGI(TAG, "Brightness setting: %d%% (not applied - RGB LCD limitation)", snippet_config.brightness);
    if (snippet_config.sleep_timeout > 0) {
        ESP_LOGI(TAG, "Screen sleep enabled: %d minutes of inactivity", snippet_config.sleep_timeout);
    } else {
        ESP_LOGI(TAG, "Screen sleep disabled");
    }

    /* ================================================================
     * BUTTON GRID CONTAINER (center of screen, moved up)
     * 5x4 grid of snippet buttons - takes most of the screen
     * ================================================================ */
    lv_obj_t *cont = lv_obj_create(main_container);
    lv_obj_set_size(cont, LVGL_PORT_H_RES, UI_GRID_HEIGHT);
    lv_obj_set_pos(cont, 0, 0);  // Start at very top, no margins
    lv_obj_set_style_bg_color(cont, lv_color_hex(bg_color), 0);  // Match screen background
    lv_obj_set_style_border_width(cont, 0, 0);  // No border
    lv_obj_set_style_pad_all(cont, 5, 0);
    lv_obj_set_style_pad_row(cont, 6, 0);      // Spacing between rows (increased from 4 to 6)
    lv_obj_set_style_pad_column(cont, 4, 0);   // Spacing between columns
    lv_obj_clear_flag(cont, LV_OBJ_FLAG_SCROLLABLE);  // Disable scrolling

    lv_obj_set_layout(cont, LV_LAYOUT_GRID);

    /* Define grid template: 4 equal columns × 5 rows using flexible sizing */
    static lv_coord_t col_dsc[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    static lv_coord_t row_dsc[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    lv_obj_set_grid_dsc_array(cont, col_dsc, row_dsc);

    /* Create 5x4 button grid (20 buttons total) */
    ESP_LOGI(TAG, "Creating 5x4 button grid (20 buttons)...");
    for (int row = 0; row < 5; row++) {
        for (int col = 0; col < 4; col++) {
            /* Create button and position in grid */
            lv_obj_t *btn = lv_btn_create(cont);
            lv_obj_set_grid_cell(btn, LV_GRID_ALIGN_STRETCH, col, 1,
                                     LV_GRID_ALIGN_STRETCH, row, 1);

            /* Log button creation for debugging (especially row 4 - the 5th row) */
            if (row == 4) {
                ESP_LOGI(TAG, "Created button at row=4 (5th row), col=%d", col);
            }

            /* Get button configuration from SD config for current page */
            const ButtonConfig *btn_cfg = snippet_config_get_button(&snippet_config, current_page, row, col);

            /* Determine button colors: use custom color if specified, otherwise use theme */
            uint32_t button_bg_color = btn_cfg && btn_cfg->bg_color ?
                                       btn_cfg->bg_color :
                                       snippet_config_get_theme_color(&snippet_config, row);

            uint32_t button_text_color = btn_cfg && btn_cfg->text_color ?
                                         btn_cfg->text_color :
                                         snippet_config_get_auto_text_color(button_bg_color);

            /* Debug logging for color values */
            if (btn_cfg && (btn_cfg->bg_color || btn_cfg->text_color)) {
                ESP_LOGI(TAG, "Button[%d,%d]: cfg_bg=0x%06"PRIx32" cfg_text=0x%06"PRIx32" -> applied_bg=0x%06"PRIx32" applied_text=0x%06"PRIx32,
                         row, col, btn_cfg->bg_color, btn_cfg->text_color, button_bg_color, button_text_color);
            }

            /* Apply button colors - completely disable all visual feedback to prevent flicker */
            lv_obj_set_style_bg_color(btn, lv_color_hex(button_bg_color), 0);
            lv_obj_set_style_bg_color(btn, lv_color_hex(button_bg_color), LV_STATE_PRESSED);  // Same color when pressed
            lv_obj_set_style_shadow_width(btn, 0, 0);  // No shadow at all
            lv_obj_set_style_shadow_width(btn, 0, LV_STATE_PRESSED);  // No shadow when pressed
            lv_obj_set_style_outline_width(btn, 0, 0);  // No outline
            lv_obj_set_style_outline_width(btn, 0, LV_STATE_PRESSED);  // No outline when pressed
            lv_obj_set_style_border_width(btn, 2, 0);  // 2px border
            lv_obj_set_style_border_width(btn, 2, LV_STATE_PRESSED);  // Same border when pressed
            lv_obj_set_style_border_color(btn, lv_color_hex(0x888888), 0);  // Dark gray border
            lv_obj_set_style_border_color(btn, lv_color_hex(0x888888), LV_STATE_PRESSED);  // Same border when pressed
            lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);  // Fully opaque
            lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_STATE_PRESSED);  // Stay fully opaque when pressed
            lv_obj_clear_flag(btn, LV_OBJ_FLAG_PRESS_LOCK);  // Don't lock on press

            /* Create label on button with themed text color */
            lv_obj_t *label = lv_label_create(btn);
            lv_obj_set_style_text_font(label, &inter_20, 0);  // Inter font with Lithuanian support
            lv_obj_set_style_text_color(label, lv_color_hex(button_text_color), 0);
            if (btn_cfg && btn_cfg->label[0]) {
                lv_label_set_text(label, btn_cfg->label);
            } else {
                lv_label_set_text(label, "");  // Empty button
            }

            lv_obj_center(label);

            /* Log label content for row 4 buttons to verify they have text */
            if (row == 4) {
                ESP_LOGI(TAG, "Row 4, Col %d label: '%s'", col, btn_cfg && btn_cfg->label[0] ? btn_cfg->label : "(empty)");
            }

            /* Store button reference for page navigation updates */
            button_grid[row][col] = btn;

            /* Log actual button position and size after grid layout (especially for row 4) */
            if (row == 4) {
                lv_coord_t x = lv_obj_get_x(btn);
                lv_coord_t y = lv_obj_get_y(btn);
                lv_coord_t width = lv_obj_get_width(btn);
                lv_coord_t height = lv_obj_get_height(btn);
                ESP_LOGI(TAG, "Row 4, Col %d position: x=%d, y=%d, width=%d, height=%d", col, x, y, width, height);
            }

            /* Add event handlers with row/col encoded in user_data (upper 8 bits = row, lower 8 bits = col) */
            uint16_t user_data = (row << 8) | col;
            lv_obj_add_event_cb(btn, btn_snippet_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)user_data);
            lv_obj_add_event_cb(btn, btn_snippet_clicked, LV_EVENT_PRESSED, (void *)(uintptr_t)user_data);
            lv_obj_add_event_cb(btn, btn_snippet_clicked, LV_EVENT_PRESSING, (void *)(uintptr_t)user_data);
            lv_obj_add_event_cb(btn, btn_snippet_clicked, LV_EVENT_RELEASED, (void *)(uintptr_t)user_data);
        }
    }

    ESP_LOGI(TAG, "Button grid creation complete: 5 rows x 4 cols = 20 buttons total");

    /* Force LVGL to update layout and check actual positions */
    lv_obj_update_layout(cont);

    /* Log container dimensions to verify */
    lv_coord_t cont_width = lv_obj_get_width(cont);
    lv_coord_t cont_height = lv_obj_get_height(cont);
    ESP_LOGI(TAG, "Button container dimensions: width=%d, height=%d", cont_width, cont_height);

    /* Now check row 4 button positions after layout update */
    for (int col = 0; col < 4; col++) {
        lv_obj_t *btn = button_grid[4][col];
        lv_coord_t x = lv_obj_get_x(btn);
        lv_coord_t y = lv_obj_get_y(btn);
        lv_coord_t width = lv_obj_get_width(btn);
        lv_coord_t height = lv_obj_get_height(btn);
        ESP_LOGI(TAG, "AFTER LAYOUT - Row 4, Col %d: x=%d, y=%d, width=%d, height=%d (y+height=%d)",
                 col, x, y, width, height, y + height);
    }

    /* ================================================================
     * NAVIGATION BAR (bottom of screen)
     * Direct page selection buttons: 1, 2, 3, 4
     * Bigger buttons with more spacing to avoid wrong presses
     * Create directly on screen to avoid any clipping issues
     * ================================================================ */
    lv_obj_t *nav_bar = lv_obj_create(scr);
    lv_obj_set_size(nav_bar, LVGL_PORT_H_RES, UI_NAV_HEIGHT);
    lv_obj_set_pos(nav_bar, 0, UI_GRID_HEIGHT);
    lv_obj_set_style_bg_color(nav_bar, lv_color_hex(bg_color), 0);  // Use configured background color
    lv_obj_set_style_border_width(nav_bar, 0, 0);  // No border
    lv_obj_set_style_pad_all(nav_bar, 12, 0);  // Padding (reduced from 15 to 12)
    lv_obj_set_style_bg_opa(nav_bar, LV_OPA_COVER, 0);  // Fully opaque
    lv_obj_clear_flag(nav_bar, LV_OBJ_FLAG_SCROLLABLE);  // Disable scrolling
    lv_obj_set_flex_flow(nav_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(nav_bar, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);  // Even spacing

    ESP_LOGI(TAG, "Navigation bar created at y=%d, height=%d (screen h=%d)",
             UI_GRID_HEIGHT, UI_NAV_HEIGHT, LVGL_PORT_V_RES);

    /* Get navigation button colors from config */
    uint32_t nav_active = snippet_config.nav_active_color ? snippet_config.nav_active_color : 0x2196F3;
    uint32_t nav_inactive = snippet_config.nav_inactive_color ? snippet_config.nav_inactive_color : 0xBBBBBB;

    /* Create 4 page selection buttons - bigger and more spaced */
    const char *page_labels[] = {"1", "2", "3", "4"};
    for (int i = 0; i < MAX_PAGES; i++) {
        lv_obj_t *btn_page = lv_btn_create(nav_bar);
        lv_obj_set_size(btn_page, UI_NAV_BUTTON_W, UI_NAV_BUTTON_H);

        /* Highlight current page with themed color */
        uint32_t nav_bg_color = (i == current_page) ? nav_active : nav_inactive;
        uint32_t nav_text_color = snippet_config_get_auto_text_color(nav_bg_color);

        lv_obj_set_style_bg_color(btn_page, lv_color_hex(nav_bg_color), 0);
        lv_obj_set_style_shadow_width(btn_page, 0, LV_STATE_PRESSED);  // No shadow

        lv_obj_t *label = lv_label_create(btn_page);
        lv_label_set_text(label, page_labels[i]);
        lv_obj_set_style_text_font(label, &inter_20, 0);  // Inter font with Lithuanian support
        lv_obj_set_style_text_color(label, lv_color_hex(nav_text_color), 0);
        lv_obj_center(label);

        lv_obj_add_event_cb(btn_page, btn_page_select_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

        /* Store reference for later updates */
        page_nav_buttons[i] = btn_page;
    }

    /* Create Bluetooth connection status indicator - small circle near Page 1 button */
    bt_indicator = lv_obj_create(nav_bar);
    lv_obj_set_size(bt_indicator, UI_BT_INDICATOR_SZ, UI_BT_INDICATOR_SZ);
    lv_obj_set_style_radius(bt_indicator, LV_RADIUS_CIRCLE, 0);  // Make it circular
    lv_obj_set_style_border_width(bt_indicator, 2, 0);  // Thin border
    lv_obj_set_style_border_color(bt_indicator, lv_color_white(), 0);
    lv_obj_clear_flag(bt_indicator, LV_OBJ_FLAG_SCROLLABLE);

    /* Position it to the left of the page buttons */
    lv_obj_align(bt_indicator, LV_ALIGN_LEFT_MID, 15, 0);

    /* Set initial color based on connection status */
    if (bt_hid_kbd_is_connected()) {
        lv_obj_set_style_bg_color(bt_indicator, lv_color_hex(0x00FF00), 0);  // Green when connected
    } else {
        lv_obj_set_style_bg_color(bt_indicator, lv_color_hex(0xFF0000), 0);  // Red when disconnected
    }

    /* Create timer to update BT indicator every second */
    lv_timer_create(bt_indicator_update_cb, 1000, NULL);

    /* Delete this one-shot timer */
    lv_timer_del(t);
}

/**
 * @brief Screen sleep monitoring task
 *
 * Checks for inactivity every 10 seconds. If configured timeout is exceeded,
 * puts screen to sleep by hiding main_container. Touch wakes it up.
 *
 * @param pvParameters Unused
 */
static void sleep_monitor_task(void *pvParameters) {
    (void)pvParameters;

    ESP_LOGI(TAG, "Sleep monitor started");

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));  // Check every 10 seconds

        // Skip if sleep is disabled
        if (snippet_config.sleep_timeout == 0) {
            continue;
        }

        // Skip if already sleeping
        if (screen_is_sleeping) {
            continue;
        }

        // Check if timeout exceeded
        uint32_t now = xTaskGetTickCount() * portTICK_PERIOD_MS;
        uint32_t inactivity_ms = now - last_activity_time;
        uint32_t timeout_ms = snippet_config.sleep_timeout * 60 * 1000;  // Convert minutes to ms

        if (inactivity_ms >= timeout_ms) {
            screen_sleep();
        }
    }
}

/**
 * @brief Application main entry point
 *
 * Initialization sequence (runs on CPU0 by default):
 * 1. Initialize NVS flash for Bluetooth pairing persistence
 * 2. Initialize SD card and load snippet configuration (CPU0 I/O core)
 * 3. Initialize Bluetooth HID keyboard (CPU0 I/O core)
 * 4. Initialize RGB LCD and LVGL (creates task on CPU1 graphics core)
 * 5. Create UI with status indicators and button grid
 * 6. Wait for Bluetooth connection
 * 7. Send welcome message when connected
 *
 * After initialization, runs idle loop forever.
 */
void app_main(void)
{
    /* Reduce log verbosity for noisy components */
    esp_log_level_set("boot", ESP_LOG_WARN);
    esp_log_level_set("octal_psram", ESP_LOG_WARN);
    esp_log_level_set("spi_flash", ESP_LOG_WARN);
    esp_log_level_set("i2c", ESP_LOG_ERROR);  // Hide old driver warning
    esp_log_level_set("sleep", ESP_LOG_WARN);
    esp_log_level_set("cpu_start", ESP_LOG_WARN);
    esp_log_level_set("heap_init", ESP_LOG_WARN);
    esp_log_level_set("esp_psram", ESP_LOG_WARN);
    esp_log_level_set("coexist", ESP_LOG_WARN);
    esp_log_level_set("esp_image", ESP_LOG_WARN);
    esp_log_level_set("MSPI Timing", ESP_LOG_WARN);
    esp_log_level_set("mmu_psram", ESP_LOG_WARN);

    /* Log application info */
    const esp_app_desc_t *app = esp_app_get_description();
    ESP_LOGI(TAG, "APP=%s IDF=%s", app->project_name, esp_get_idf_version());
    ESP_LOGI(TAG, "BUILD=%s %s", app->date, app->time);

    /* Check reset reason for crash detection */
    esp_reset_reason_t reset_reason = esp_reset_reason();
    const char *reason_str;
    switch (reset_reason) {
        case ESP_RST_UNKNOWN:   reason_str = "UNKNOWN"; break;
        case ESP_RST_POWERON:   reason_str = "POWER_ON"; break;
        case ESP_RST_SW:        reason_str = "SOFTWARE"; break;
        case ESP_RST_PANIC:     reason_str = "PANIC/EXCEPTION"; break;
        case ESP_RST_INT_WDT:   reason_str = "INTERRUPT_WDT"; break;
        case ESP_RST_TASK_WDT:  reason_str = "TASK_WDT"; break;
        case ESP_RST_WDT:       reason_str = "OTHER_WDT"; break;
        case ESP_RST_DEEPSLEEP: reason_str = "DEEP_SLEEP"; break;
        case ESP_RST_BROWNOUT:  reason_str = "BROWNOUT"; break;
        case ESP_RST_SDIO:      reason_str = "SDIO"; break;
        default:                reason_str = "OTHER"; break;
    }
    ESP_LOGI(TAG, "Reset reason: %s", reason_str);
    if (reset_reason == ESP_RST_PANIC || reset_reason == ESP_RST_INT_WDT ||
        reset_reason == ESP_RST_TASK_WDT || reset_reason == ESP_RST_WDT) {
        ESP_LOGW(TAG, "*** CRASH DETECTED - Previous run ended abnormally ***");
    }

    /* ================================================================
     * STEP 0: Initialize NVS (Non-Volatile Storage)
     * Required for Bluetooth pairing/bonding persistence
     * ================================================================ */
    ESP_LOGI(TAG, "Init NVS");
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        /* NVS partition corrupted - erase and reinitialize */
        ESP_LOGI(TAG, "NVS partition was truncated and needs to be erased");
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* ================================================================
     * STEP 1: Initialize CH422G for SD card routing (cold boot only)
     * Will skip on soft reset to avoid hang
     * ================================================================ */
    ESP_LOGI(TAG, "Init CH422G for SD card routing");
    ESP_ERROR_CHECK(ch422g_init_sd_routing());

    /* ================================================================
     * STEP 2: Initialize SD card and load snippet configuration
     * Runs on CPU0 (I/O core)
     * Falls back to default 0-9 keyboard if SD unavailable
     * Note: Power cycle the device to reload configuration from SD card
     * ================================================================ */
    ESP_LOGI(TAG, "Init SD card");

    if (snippet_config_init(&snippet_config, &sd_config, SD_MOUNT_POINT)) {
        ESP_LOGI(TAG, "SD card initialized, snippets loaded from file");
    } else {
        ESP_LOGW(TAG, "SD card not available, using default snippets (0-9 keyboard)");
    }

    ESP_LOGI(TAG, "Power cycle device to reload configuration from SD card");

    /* Start screen sleep monitoring task on CPU0 (I/O core) */
    xTaskCreatePinnedToCore(sleep_monitor_task, "sleep_monitor", 2048, NULL, 1, NULL, 0);
    ESP_LOGI(TAG, "Screen sleep monitor started");

    /* ================================================================
     * STEP 3: Initialize Bluetooth HID keyboard
     * Runs on CPU0 (I/O core)
     * Starts BLE advertising for pairing
     * ================================================================ */
    ESP_LOGI(TAG, "Init Bluetooth HID");
    ESP_ERROR_CHECK(bt_hid_kbd_init());
    ESP_LOGI(TAG, "Bluetooth ready - pair with 'ESP32-S3 LVGL Keyboard'");

    /* ================================================================
     * STEP 4: Initialize RGB LCD and LVGL graphics
     * Creates LVGL task on CPU1 (graphics core)
     * Also initializes CH422G for touch panel routing
     * ================================================================ */
    ESP_ERROR_CHECK(waveshare_esp32_s3_rgb_lcd_init());
    vTaskDelay(pdMS_TO_TICKS(800));  // Allow LCD initialization to complete

    /* Create UI from LVGL task context */
    ESP_LOGI(TAG, "Create UI");
    while (!lvgl_port_lock(0)) vTaskDelay(pdMS_TO_TICKS(50));  // Wait for LVGL lock
    lv_timer_create(ui_create_once_cb, 200, NULL);  // Schedule UI creation
    lvgl_port_unlock();

    /* ================================================================
     * STEP 5: Wait for Bluetooth connection
     * Polls connection status every 500ms
     * ================================================================ */
    ESP_LOGI(TAG, "Waiting for Bluetooth connection...");
    while (!bt_hid_kbd_is_connected()) {
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    ESP_LOGI(TAG, "Bluetooth connected!");

    /* ================================================================
     * IDLE LOOP
     * Main task stays alive but does nothing
     * All work happens in:
     * - LVGL task (CPU1) - UI updates and touch handling
     * - BT task (CPU0) - Bluetooth events and HID reports
     * ================================================================ */
    while (1) vTaskDelay(pdMS_TO_TICKS(1000));
}
