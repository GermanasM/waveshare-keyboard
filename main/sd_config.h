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
#define BUTTONS_PER_PAGE 16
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
 * @brief Button configuration structure
 */
typedef struct {
    char label[MAX_LABEL_LEN];
    char snippet[MAX_SNIPPET_LEN];
    char double_tap_snippet[MAX_SNIPPET_LEN];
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

#endif // SD_CONFIG_H
