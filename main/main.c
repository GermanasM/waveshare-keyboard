/**
 * @file main.c
 * @brief Main application for ESP32-S3 BLE HID Keyboard with LVGL UI
 *
 * Features:
 * - 4x4 grid of snippet buttons (16 buttons per page, 4 pages total)
 * - SD card configuration for snippet loading
 * - BLE HID keyboard over Bluetooth
 * - Touch-based UI with LVGL
 * - Dual-core architecture:
 *   CPU0: BLE + SD card I/O
 *   CPU1: LVGL graphics + touch input
 * - Colored status indicators for SD and BLE (auto-hide after 5 seconds)
 * - Double-tap support for alternate snippets
 * - Page navigation with Prev/Next buttons
 *
 * Hardware: Waveshare ESP32-S3 with RGB LCD and GT911 touch
 */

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

static const char *TAG = "ui16";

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
 * - sd_status_indicator, ble_status_indicator: Status badges (auto-hide after 5s)
 * - status_bar: Container for status indicators (deleted after 5s)
 */
static snippet_config_t snippet_config;
static uint8_t current_page = 0;
static lv_obj_t *button_grid[4][4];  // 4x4 grid of snippet buttons
static lv_obj_t *sd_status_indicator;
static lv_obj_t *ble_status_indicator;
static lv_obj_t *status_bar;

/**
 * Double-tap detection
 * Tracks last tap time for each button to detect double-taps
 * Timeout: 400ms between taps
 */
static uint32_t last_tap_time[4][4] = {0};
static lv_timer_t *pending_tap_timers[4][4] = {NULL};
#define DOUBLE_TAP_MS 400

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
 * @brief Button click event handler with non-blocking double-tap detection
 *
 * Uses LVGL timers instead of vTaskDelay to avoid blocking the event loop.
 */
static void btn_snippet_clicked(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }

    uint8_t row = (uint8_t)((uintptr_t)lv_event_get_user_data(e) >> 8);
    uint8_t col = (uint8_t)((uintptr_t)lv_event_get_user_data(e) & 0xFF);

    if (!bt_hid_kbd_is_connected()) {
        ESP_LOGW(TAG, "Bluetooth not connected");
        return;
    }

    const ButtonConfig *btn_cfg = snippet_config_get_button(&snippet_config, current_page, row, col);
    if (!btn_cfg || btn_cfg->label[0] == '\0') {
        return;
    }

    uint32_t now = xTaskGetTickCount() * portTICK_PERIOD_MS;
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

/**
 * @brief Update BLE status indicator to green when connected
 *
 * Changes the BLE status badge color from red to green.
 * Uses LVGL port locking for thread-safe UI updates.
 */
static void update_ble_status_connected(void)
{
    if (ble_status_indicator) {
        while (!lvgl_port_lock(0)) vTaskDelay(pdMS_TO_TICKS(10));
        lv_obj_set_style_bg_color(ble_status_indicator, lv_color_hex(0x00AA00), 0); // Green
        lvgl_port_unlock();
    }
}

/**
 * @brief LVGL timer callback to hide status indicators
 *
 * Called once after 5 seconds to hide SD and BLE status badges.
 * Deletes the timer after execution (one-shot timer).
 *
 * @param timer LVGL timer object (will be deleted)
 */
static void hide_status_indicators_cb(lv_timer_t *timer)
{
    /* Delete the entire status bar to free memory and stop rendering it */
    if (status_bar) {
        lv_obj_del(status_bar);
        status_bar = NULL;
        sd_status_indicator = NULL;
        ble_status_indicator = NULL;
    }
    /* Delete timer (one-shot behavior) */
    lv_timer_del(timer);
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

    current_page = new_page;
    ESP_LOGI(TAG, "Switched to page: %d", current_page);

    /* Update all button labels for the new page */
    for (int row = 0; row < 4; row++) {
        for (int col = 0; col < 4; col++) {
            const ButtonConfig *btn_cfg = snippet_config_get_button(&snippet_config, current_page, row, col);
            lv_obj_t *label = lv_obj_get_child(button_grid[row][col], 0);
            if (btn_cfg && btn_cfg->label[0]) {
                lv_label_set_text(label, btn_cfg->label);
            } else {
                lv_label_set_text(label, "");  // Empty button
            }
        }
    }
}

/**
 * @brief Create main UI (one-time LVGL timer callback)
 *
 * Builds the complete UI layout:
 * - Status bar with SD and BLE indicators (auto-hide after 5s)
 * - 4x4 grid of snippet buttons (16 buttons per page)
 * - Navigation bar with Prev/Next buttons and page indicator
 *
 * Called once from LVGL task context, then deletes itself.
 *
 * @param t LVGL timer object (will be deleted after UI creation)
 */
static void ui_create_once_cb(lv_timer_t *t)
{
    (void)t;

    lv_obj_t *scr = lv_scr_act();

    /* Set screen background to white */
    lv_obj_set_style_bg_color(scr, lv_color_hex(0xFFFFFF), 0);

    /* ================================================================
     * STATUS BAR (top of screen)
     * Shows SD and BLE status indicators
     * ================================================================ */
    status_bar = lv_obj_create(scr);
    lv_obj_set_size(status_bar, 800, 40);  // Full width (800x480 display)
    lv_obj_set_pos(status_bar, 0, 0);
    lv_obj_set_style_bg_color(status_bar, lv_color_hex(0x333333), 0);  // Dark gray
    lv_obj_set_style_border_width(status_bar, 0, 0);
    lv_obj_set_style_pad_all(status_bar, 8, 0);
    lv_obj_set_flex_flow(status_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(status_bar, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    /* SD Card Status Indicator - Green if loaded, Red if error */
    sd_status_indicator = lv_obj_create(status_bar);
    lv_obj_set_size(sd_status_indicator, 60, 24);
    lv_obj_set_style_radius(sd_status_indicator, 4, 0);
    lv_obj_set_style_border_width(sd_status_indicator, 0, 0);

    /* Set color based on SD availability */
    if (snippet_config_is_sd_available(&snippet_config)) {
        lv_obj_set_style_bg_color(sd_status_indicator, lv_color_hex(0x00AA00), 0); // Green - OK
    } else {
        lv_obj_set_style_bg_color(sd_status_indicator, lv_color_hex(0xCC0000), 0); // Red - Error
    }

    /* "SD" label in white */
    lv_obj_t *sd_label = lv_label_create(sd_status_indicator);
    lv_label_set_text(sd_label, "SD");
    lv_obj_set_style_text_color(sd_label, lv_color_hex(0xFFFFFF), 0);  // White
    lv_obj_center(sd_label);

    /* Spacer between SD and BLE indicators */
    lv_obj_t *spacer1 = lv_obj_create(status_bar);
    lv_obj_set_size(spacer1, 15, 1);
    lv_obj_set_style_bg_opa(spacer1, LV_OPA_TRANSP, 0);  // Transparent
    lv_obj_set_style_border_width(spacer1, 0, 0);

    /* BLE Status Indicator - Initially red, turns green when connected */
    ble_status_indicator = lv_obj_create(status_bar);
    lv_obj_set_size(ble_status_indicator, 60, 24);
    lv_obj_set_style_radius(ble_status_indicator, 4, 0);
    lv_obj_set_style_border_width(ble_status_indicator, 0, 0);
    lv_obj_set_style_bg_color(ble_status_indicator, lv_color_hex(0xCC0000), 0); // Red - Not connected

    /* "BLE" label in white */
    lv_obj_t *ble_label = lv_label_create(ble_status_indicator);
    lv_label_set_text(ble_label, "BLE");
    lv_obj_set_style_text_color(ble_label, lv_color_hex(0xFFFFFF), 0);  // White
    lv_obj_center(ble_label);

    /* Create one-shot timer to hide status indicators after 5 seconds */
    lv_timer_create(hide_status_indicators_cb, 5000, NULL);

    /* ================================================================
     * BUTTON GRID CONTAINER (center of screen)
     * 4x4 grid of snippet buttons
     * ================================================================ */
    lv_obj_t *cont = lv_obj_create(scr);
    lv_obj_set_size(cont, 800, 390);  // Full width, more height for bigger buttons
    lv_obj_set_pos(cont, 0, 45);
    lv_obj_set_style_bg_color(cont, lv_color_hex(0xFFFFFF), 0);  // White background
    lv_obj_set_style_border_width(cont, 0, 0);  // No border
    lv_obj_set_style_pad_all(cont, 5, 0);
    lv_obj_set_style_pad_row(cont, 5, 0);      // Vertical spacing
    lv_obj_set_style_pad_column(cont, 5, 0);   // Horizontal spacing

    lv_obj_set_layout(cont, LV_LAYOUT_GRID);

    /* Define grid template: 4 equal columns × 4 rows using flexible sizing */
    static lv_coord_t col_dsc[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    static lv_coord_t row_dsc[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    lv_obj_set_grid_dsc_array(cont, col_dsc, row_dsc);

    /* Create 4x4 button grid (16 buttons total) */
    for (int row = 0; row < 4; row++) {
        for (int col = 0; col < 4; col++) {
            /* Create button and position in grid */
            lv_obj_t *btn = lv_btn_create(cont);
            lv_obj_set_grid_cell(btn, LV_GRID_ALIGN_STRETCH, col, 1,
                                     LV_GRID_ALIGN_STRETCH, row, 1);

            /* Gray button background - completely disable all visual feedback to prevent flicker */
            lv_obj_set_style_bg_color(btn, lv_color_hex(0xAAAAAA), 0);  // Medium gray (darker)
            lv_obj_set_style_bg_color(btn, lv_color_hex(0xAAAAAA), LV_STATE_PRESSED);  // Same color when pressed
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

            /* Create label on button */
            lv_obj_t *label = lv_label_create(btn);
            lv_obj_set_style_text_font(label, &lv_font_montserrat_20, 0);  // Bigger font
            lv_obj_set_style_text_color(label, lv_color_hex(0x000000), 0);  // Black text

            /* Get button configuration from SD config for current page */
            const ButtonConfig *btn_cfg = snippet_config_get_button(&snippet_config, current_page, row, col);
            if (btn_cfg && btn_cfg->label[0]) {
                lv_label_set_text(label, btn_cfg->label);
            } else {
                lv_label_set_text(label, "");  // Empty button
            }

            lv_obj_center(label);

            /* Store button reference for page navigation updates */
            button_grid[row][col] = btn;

            /* Add click event handler with row/col encoded in user_data (upper 8 bits = row, lower 8 bits = col) */
            uint16_t user_data = (row << 8) | col;
            lv_obj_add_event_cb(btn, btn_snippet_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)user_data);
        }
    }

    /* ================================================================
     * NAVIGATION BAR (bottom of screen)
     * Direct page selection buttons: 1, 2, 3, 4
     * ================================================================ */
    lv_obj_t *nav_bar = lv_obj_create(scr);
    lv_obj_set_size(nav_bar, 800, 45);  // Full width
    lv_obj_set_pos(nav_bar, 0, 435);  // Bottom of screen (480 - 45 = 435)
    lv_obj_set_style_bg_color(nav_bar, lv_color_hex(0xFFFFFF), 0);  // White background
    lv_obj_set_style_border_width(nav_bar, 0, 0);  // No border
    lv_obj_set_style_pad_all(nav_bar, 10, 0);
    lv_obj_set_flex_flow(nav_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(nav_bar, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    /* Create 4 page selection buttons */
    const char *page_labels[] = {"1", "2", "3", "4"};
    for (int i = 0; i < MAX_PAGES; i++) {
        lv_obj_t *btn_page = lv_btn_create(nav_bar);
        lv_obj_set_size(btn_page, 60, 35);

        /* Highlight current page with darker color */
        if (i == current_page) {
            lv_obj_set_style_bg_color(btn_page, lv_color_hex(0x777777), 0);  // Dark gray for active page
        } else {
            lv_obj_set_style_bg_color(btn_page, lv_color_hex(0xAAAAAA), 0);  // Light gray for inactive
        }
        lv_obj_set_style_shadow_width(btn_page, 0, LV_STATE_PRESSED);  // No shadow

        lv_obj_t *label = lv_label_create(btn_page);
        lv_label_set_text(label, page_labels[i]);
        lv_obj_set_style_text_font(label, &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_color(label, lv_color_hex(0x000000), 0);  // Black text
        lv_obj_center(label);

        lv_obj_add_event_cb(btn_page, btn_page_select_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
    }

    /* Delete this one-shot timer */
    lv_timer_del(t);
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
    /* Log application info */
    const esp_app_desc_t *app = esp_app_get_description();
    ESP_LOGI(TAG, "APP=%s IDF=%s", app->project_name, esp_get_idf_version());
    ESP_LOGI(TAG, "BUILD=%s %s", app->date, app->time);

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
     * STEP 1: Initialize SD card and load snippet configuration
     * Runs on CPU0 (I/O core)
     * Falls back to default 0-9 keyboard if SD unavailable
     * ================================================================ */
    ESP_LOGI(TAG, "Init SD card");
    sd_spi_config_t sd_config = {
        .mosi = SD_MOSI_PIN,
        .miso = SD_MISO_PIN,
        .clk = SD_CLK_PIN,
        .cs = SD_CS_PIN
    };

    if (snippet_config_init(&snippet_config, &sd_config, SD_MOUNT_POINT)) {
        ESP_LOGI(TAG, "SD card initialized, snippets loaded from file");
    } else {
        ESP_LOGW(TAG, "SD card not available, using default snippets (0-9 keyboard)");
    }

    /* ================================================================
     * STEP 2: Initialize Bluetooth HID keyboard
     * Runs on CPU0 (I/O core)
     * Starts BLE advertising for pairing
     * ================================================================ */
    ESP_LOGI(TAG, "Init Bluetooth HID");
    ESP_ERROR_CHECK(bt_hid_kbd_init());
    ESP_LOGI(TAG, "Bluetooth ready - pair with 'ESP32-S3 LVGL Keyboard'");

    /* ================================================================
     * STEP 3: Initialize RGB LCD and LVGL graphics
     * Creates LVGL task on CPU1 (graphics core)
     * ================================================================ */
    ESP_ERROR_CHECK(waveshare_esp32_s3_rgb_lcd_init());
    vTaskDelay(pdMS_TO_TICKS(800));  // Allow LCD initialization to complete

    /* Create UI from LVGL task context */
    ESP_LOGI(TAG, "Create UI");
    while (!lvgl_port_lock(0)) vTaskDelay(pdMS_TO_TICKS(50));  // Wait for LVGL lock
    lv_timer_create(ui_create_once_cb, 200, NULL);  // Schedule UI creation
    lvgl_port_unlock();

    /* ================================================================
     * STEP 4: Wait for Bluetooth connection
     * Polls connection status every 500ms
     * ================================================================ */
    ESP_LOGI(TAG, "Waiting for Bluetooth connection...");
    while (!bt_hid_kbd_is_connected()) {
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    /* Update BLE status indicator to green */
    ESP_LOGI(TAG, "Bluetooth connected!");
    update_ble_status_connected();

    /* ================================================================
     * IDLE LOOP
     * Main task stays alive but does nothing
     * All work happens in:
     * - LVGL task (CPU1) - UI updates and touch handling
     * - BT task (CPU0) - Bluetooth events and HID reports
     * ================================================================ */
    while (1) vTaskDelay(pdMS_TO_TICKS(1000));
}
