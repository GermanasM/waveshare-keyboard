/**
 * @file sd_config.h
 * @brief SD Card configuration file parser for BLE keyboard snippets
 * 
 * Reads ESP32-S3_keyb_snippets.txt from SD card and parses button configurations
 * Supports escape sequences: \n \t \e \l \r \u \d \b \del
 */

#ifndef SD_CONFIG_H
#define SD_CONFIG_H

#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_log.h"

// Configuration constants
#define MAX_PAGES 4
#define BUTTONS_PER_PAGE 20  // 5x4 grid
#define MAX_LABEL_LEN 16
#define MAX_SNIPPET_LEN 256
#define CONFIG_FILENAME "/snippets.txt"

// Special key codes (HID usage IDs)
#define KEY_ENTER 0x28
#define KEY_ESC 0x29
#define KEY_BACKSPACE 0x2A
#define KEY_TAB 0x2B
#define KEY_DELETE 0x4C
#define KEY_RIGHT_ARROW 0x4F
#define KEY_LEFT_ARROW 0x50
#define KEY_DOWN_ARROW 0x51
#define KEY_UP_ARROW 0x52

/**
 * @brief Predefined color themes
 */
typedef enum {
    THEME_BLUE = 0,
    THEME_GREEN,
    THEME_ORANGE,
    THEME_PURPLE,
    THEME_RED,
    THEME_TEAL,
    THEME_CUSTOM,
    THEME_COUNT
} ColorTheme;

/**
 * @brief Secondary action trigger mode
 */
typedef enum {
    SECONDARY_ACTION_DOUBLE_TAP = 0,
    SECONDARY_ACTION_LONG_PRESS = 1
} SecondaryActionMode;

/**
 * @brief Button configuration structure
 */
typedef struct {
    char label[MAX_LABEL_LEN];
    char snippet[MAX_SNIPPET_LEN];
    char double_tap_snippet[MAX_SNIPPET_LEN];
    uint32_t bg_color;      // Button background color (0xRRGGBB), 0 = use theme
    uint32_t text_color;    // Button text color (0xRRGGBB), 0 = auto (white/black based on bg)
} ButtonConfig;

/**
 * @brief Page configuration structure
 */
typedef struct {
    ButtonConfig buttons[BUTTONS_PER_PAGE]; // 4x4 grid
} PageConfig;

/**
 * @brief SPI pin configuration for SD card
 */
typedef struct {
    int mosi;
    int miso;
    int clk;
    int cs;
} sd_spi_config_t;

/**
 * @brief Main configuration manager
 */
typedef struct {
    PageConfig pages[MAX_PAGES];
    bool sd_available;
    sdmmc_card_t *card;
    const char* mount_point;
    ColorTheme theme;           // Global theme (can be overridden per button)
    uint32_t bg_color;          // Background color (0 = light gray default)
    uint32_t nav_active_color;  // Active navigation button color
    uint32_t nav_inactive_color; // Inactive navigation button color
    SecondaryActionMode secondary_action_mode; // Double-tap or long-press for secondary function
    uint8_t brightness;         // Screen brightness (0-100%)
    uint8_t sleep_timeout;      // Screen sleep timeout in minutes (0=disabled, 5/10/15)
} snippet_config_t;

/**
 * @brief Initialize SD card and load configuration
 * @param config Configuration structure
 * @param spi_config SPI pin configuration
 * @param mount_point Mount point (e.g., "/sdcard")
 * @return true if successful, false otherwise
 */
bool snippet_config_init(snippet_config_t *config, const sd_spi_config_t *spi_config, const char *mount_point);

/**
 * @brief Deinitialize and unmount SD card
 * @param config Configuration structure
 */
void snippet_config_deinit(snippet_config_t *config);

/**
 * @brief Load configuration from SD card
 * @param config Configuration structure
 * @return true if successful, false if using defaults
 */
bool snippet_config_load(snippet_config_t *config);

/**
 * @brief Get button configuration
 * @param config Configuration structure
 * @param page Page number (0-3)
 * @param row Row number (0-3)
 * @param col Column number (0-3)
 * @return Pointer to ButtonConfig or NULL if invalid
 */
const ButtonConfig* snippet_config_get_button(const snippet_config_t *config, uint8_t page, uint8_t row, uint8_t col);

/**
 * @brief Get button by index
 * @param config Configuration structure
 * @param page Page number (0-3)
 * @param index Button index (0-15)
 * @return Pointer to ButtonConfig or NULL if invalid
 */
const ButtonConfig* snippet_config_get_button_by_index(const snippet_config_t *config, uint8_t page, uint8_t index);

/**
 * @brief Check if SD card is available
 * @param config Configuration structure
 * @return true if SD card is mounted
 */
bool snippet_config_is_sd_available(const snippet_config_t *config);

/**
 * @brief Process escape sequences in snippet string
 * @param input Input string with escape sequences
 * @param output Output buffer
 * @param max_len Maximum output length
 * @return Number of characters written
 */
int snippet_config_process_escapes(const char* input, char* output, size_t max_len);

/**
 * @brief Get theme color for button by row
 * @param config Configuration structure
 * @param row Button row (0-3)
 * @return RGB color value (0xRRGGBB)
 */
uint32_t snippet_config_get_theme_color(const snippet_config_t *config, uint8_t row);

/**
 * @brief Calculate text color (white or black) based on background brightness
 * @param bg_color Background color (0xRRGGBB)
 * @return Text color (0xFFFFFF for white, 0x000000 for black)
 */
uint32_t snippet_config_get_auto_text_color(uint32_t bg_color);

/**
 * @brief Reload configuration from SD card (for hot-swap support)
 * @param config Configuration structure
 * @param spi_config SPI pin configuration
 * @return true if reload successful, false if card not available
 */
bool snippet_config_reload(snippet_config_t *config, const sd_spi_config_t *spi_config);

/**
 * @brief Check if SD card is still present and accessible
 * @param config Configuration structure
 * @return true if card is present and responsive
 */
bool snippet_config_check_card_present(snippet_config_t *config);

#endif // SD_CONFIG_H
