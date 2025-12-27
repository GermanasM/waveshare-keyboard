/**
 * @file sd_config.c
 * @brief SD Card Configuration Parser for Snippet-Based Keyboard
 *
 * Implements loading and parsing of snippet configuration from SD card.
 * Uses FAT filesystem over SPI to read text configuration files.
 *
 * Configuration file format (ESP32-S3_keyb_snippets.txt):
 * - [PAGE X] markers define pages (1-4)
 * - Each line: "Label";"Snippet";"Double-tap snippet"
 * - Escape sequences: \n (Enter), \t (Tab), \e (Esc), \l \r \u \d (arrows)
 *
 * Falls back to default configuration (0-9 keyboard) if SD card unavailable.
 */

#include "sd_config.h"
#include <stdlib.h>
#include <ctype.h>
#include <dirent.h>

static const char *TAG = "sd_config";

/* Forward declarations for internal helper functions */
static void load_defaults(snippet_config_t *config);
static bool parse_line(const char* line, ButtonConfig* btn);

/**
 * @brief Initialize SD card and load snippet configuration
 *
 * Performs complete SD card initialization sequence:
 * 1. Configure and initialize SPI bus for SD card communication
 * 2. Mount FAT filesystem from SD card
 * 3. Attempt to load snippet configuration from file
 * 4. Fall back to defaults if SD card unavailable or file not found
 *
 * @param config Pointer to configuration structure to initialize
 * @param spi_config SPI pin configuration (MOSI, MISO, CLK, CS)
 * @param mount_point Mount point path (e.g., "/sdcard")
 * @return true if SD card mounted and config loaded successfully
 *         false if SD unavailable (defaults loaded instead)
 */
bool snippet_config_init(snippet_config_t *config, const sd_spi_config_t *spi_config, const char *mount_point) {
    /* Validate input parameters */
    if (!config || !spi_config || !mount_point) {
        return false;
    }

    /* Initialize structure to zero and set initial state */
    memset(config, 0, sizeof(snippet_config_t));
    config->mount_point = mount_point;
    config->sd_available = false;  // Will be set to true if mount succeeds

    ESP_LOGI(TAG, "Initializing SD card");

    /* Configure SPI host for SD card communication */
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;  // Use default frequency (~20MHz)

    /* Configure SPI bus pins and settings */
    spi_bus_config_t bus_cfg = {
        .mosi_io_num = spi_config->mosi,  // Master Out Slave In
        .miso_io_num = spi_config->miso,  // Master In Slave Out
        .sclk_io_num = spi_config->clk,   // Serial Clock
        .quadwp_io_num = -1,              // Not used (quad mode not supported)
        .quadhd_io_num = -1,              // Not used
        .max_transfer_sz = 4000,          // Maximum transfer size in bytes
    };

    /* Initialize SPI bus with DMA support */
    ESP_LOGI(TAG, "Initializing SPI bus on slot %d (MOSI=%d, MISO=%d, CLK=%d, CS=%d)",
             host.slot, spi_config->mosi, spi_config->miso, spi_config->clk, spi_config->cs);
    esp_err_t ret = spi_bus_initialize(host.slot, &bus_cfg, SDSPI_DEFAULT_DMA);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize SPI bus: %s (0x%x)", esp_err_to_name(ret), ret);
        load_defaults(config);  // Fall back to default snippets
        return false;
    }
    ESP_LOGI(TAG, "SPI bus initialized successfully");
    
    /* Configure SD card device on the SPI bus */
    sdspi_device_config_t slot_config = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_config.gpio_cs = spi_config->cs;    // Chip Select pin
    slot_config.host_id = host.slot;         // SPI host slot number

    /* Configure FAT filesystem mount options */
    esp_vfs_fat_sdmmc_mount_config_t mount_config = {
        .format_if_mount_failed = false,     // Don't format if mount fails
        .max_files = 5,                       // Max open files simultaneously
        .allocation_unit_size = 16 * 1024     // 16KB allocation units
    };

    /* Attempt to mount FAT filesystem from SD card */
    ESP_LOGI(TAG, "Attempting to mount FAT filesystem...");
    ret = esp_vfs_fat_sdspi_mount(mount_point, &host, &slot_config, &mount_config, &config->card);

    if (ret != ESP_OK) {
        /* Mount failed - log specific error and clean up */
        if (ret == ESP_FAIL) {
            ESP_LOGE(TAG, "Failed to mount filesystem - no valid FAT partition found");
        } else {
            ESP_LOGE(TAG, "Failed to initialize SD card: %s (0x%x)", esp_err_to_name(ret), ret);
        }
        ESP_LOGW(TAG, "Check: SD card inserted? Card formatted as FAT32? Correct wiring?");
        spi_bus_free(host.slot);  // Free SPI bus resources
        load_defaults(config);     // Use default configuration
        return false;
    }

    /* Mount succeeded - mark SD as available */
    ESP_LOGI(TAG, "SD card mounted successfully");
    config->sd_available = true;

    /* Try to load snippet configuration from file */
    if (!snippet_config_load(config)) {
        ESP_LOGW(TAG, "Using default configuration");
        load_defaults(config);  // File not found or parse error - use defaults
        return false;
    }

    return true;  // Success: SD mounted and config loaded
}

/**
 * @brief Clean up and unmount SD card
 *
 * Unmounts the FAT filesystem and frees SPI bus resources.
 * Safe to call even if SD card was never successfully mounted.
 *
 * @param config Configuration structure to deinitialize
 */
void snippet_config_deinit(snippet_config_t *config) {
    if (!config) return;

    /* Unmount SD card and free resources if it was mounted */
    if (config->sd_available && config->card) {
        esp_vfs_fat_sdcard_unmount(config->mount_point, config->card);
        spi_bus_free(config->card->host.slot);
        ESP_LOGI(TAG, "SD card unmounted");
    }

    /* Clear state */
    config->sd_available = false;
    config->card = NULL;
}

/**
 * @brief Load snippet configuration from file on SD card
 *
 * Reads and parses the configuration file (ESP32-S3_keyb_snippets.txt).
 * File format:
 * - [PAGE X] markers indicate page sections (X = 1-4)
 * - Button lines: "Label";"Snippet";"Double-tap snippet"
 * - Comments start with #
 * - Escape sequences are processed: \n \t \e \l \r \u \d \b \del
 *
 * @param config Configuration structure (must have SD already mounted)
 * @return true if file loaded and parsed successfully
 *         false if file not found or parse error
 */
bool snippet_config_load(snippet_config_t *config) {
    /* Verify SD card is available */
    if (!config || !config->sd_available) {
        return false;
    }
    
    /* List directory contents for debugging */
    ESP_LOGI(TAG, "Listing SD card root directory:");
    DIR *dir = opendir(config->mount_point);
    if (dir) {
        struct dirent *entry;
        while ((entry = readdir(dir)) != NULL) {
            ESP_LOGI(TAG, "  Found: '%s' (type=%d)", entry->d_name, entry->d_type);
        }
        closedir(dir);
    } else {
        ESP_LOGW(TAG, "Could not open directory: %s", config->mount_point);
    }

    /* Build full path to configuration file */
    char filepath[128];
    snprintf(filepath, sizeof(filepath), "%s%s", config->mount_point, CONFIG_FILENAME);

    /* Open configuration file for reading */
    ESP_LOGI(TAG, "Attempting to open: %s", filepath);
    FILE *file = fopen(filepath, "r");
    if (!file) {
        ESP_LOGE(TAG, "Failed to open %s - file not found or cannot read", filepath);
        ESP_LOGW(TAG, "Expected file: %s", CONFIG_FILENAME);
        return false;
    }
    ESP_LOGI(TAG, "SUCCESS: File opened: %s", filepath);

    ESP_LOGI(TAG, "File opened successfully, parsing configuration...");

    /* Parser state */
    int current_page = -1;      // Current page being parsed (-1 = no page yet)
    int button_index = 0;       // Button index within current page (0-15)
    char line[512];             // Line buffer

    /* Read and parse file line by line */
    while (fgets(line, sizeof(line), file)) {
        /* Remove trailing newline/carriage return characters */
        size_t len = strlen(line);
        while (len > 0 && (line[len-1] == '\n' || line[len-1] == '\r')) {
            line[--len] = '\0';
        }

        /* Trim leading whitespace */
        char *trimmed = line;
        while (*trimmed == ' ' || *trimmed == '\t') trimmed++;

        /* Skip empty lines and comment lines */
        if (trimmed[0] == '\0' || trimmed[0] == '#') {
            continue;
        }

        /* Check for page marker: [PAGE X] */
        if (strncmp(trimmed, "[PAGE ", 6) == 0) {
            current_page = trimmed[6] - '1';  // Convert '1'-'4' to 0-3
            if (current_page >= 0 && current_page < MAX_PAGES) {
                button_index = 0;  // Reset button counter for new page
                ESP_LOGI(TAG, "Loading Page %d", current_page + 1);
            } else {
                current_page = -1;  // Invalid page number - skip until next valid page
            }
            continue;
        }

        /* Parse button configuration line if we're in a valid page */
        if (current_page >= 0 && button_index < BUTTONS_PER_PAGE) {
            if (parse_line(trimmed, &config->pages[current_page].buttons[button_index])) {
                button_index++;  // Move to next button slot
            }
        }
    }

    fclose(file);
    ESP_LOGI(TAG, "Configuration loaded successfully");
    return true;
}

/**
 * @brief Parse a single button configuration line
 *
 * Expected format: "Label";"Snippet";"Double-tap snippet"
 * - All three fields are quoted strings separated by semicolons
 * - Escape sequences within strings are preserved (processed later)
 * - Backslash escaping is supported within quotes
 *
 * @param line Input line to parse (trimmed, no comments)
 * @param btn Output button configuration structure
 * @return true if parsed successfully (at least label found)
 *         false if parse error or invalid format
 */
static bool parse_line(const char* line, ButtonConfig* btn) {
    /* Copy line to temporary buffer for modification */
    char temp[512];
    strncpy(temp, line, sizeof(temp) - 1);
    temp[sizeof(temp) - 1] = '\0';

    /* Array to hold pointers to the three parts: label, snippet, double-tap */
    char* parts[3] = {NULL, NULL, NULL};
    int part_idx = 0;
    char* p = temp;

    /* Parse up to 3 quoted strings */
    while (*p && part_idx < 3) {
        /* Skip whitespace before quote */
        while (*p == ' ' || *p == '\t') p++;

        /* Find opening quote */
        if (*p == '"') {
            p++;  // Skip opening quote
            parts[part_idx] = p;  // Mark start of string content

            /* Find closing quote, handling escaped characters */
            while (*p && *p != '"') {
                if (*p == '\\' && *(p+1)) {
                    p++;  // Skip escape character (both \ and next char preserved)
                }
                p++;
            }

            if (*p == '"') {
                *p = '\0';  // Null-terminate the string
                p++;        // Move past closing quote
                part_idx++;
            }

            /* Skip semicolon separator and whitespace */
            while (*p == ';' || *p == ' ' || *p == '\t') p++;
        } else {
            break;  // Not a quoted string - stop parsing
        }
    }

    /* Validate: need at least a label (parts[0]) */
    if (part_idx < 1) {
        return false;  // Invalid line format
    }
    
    /* Copy label (no escape processing needed for labels) */
    strncpy(btn->label, parts[0], MAX_LABEL_LEN - 1);
    btn->label[MAX_LABEL_LEN - 1] = '\0';

    /* Process snippet with escape sequence conversion */
    if (parts[1]) {
        snippet_config_process_escapes(parts[1], btn->snippet, MAX_SNIPPET_LEN);
    } else {
        btn->snippet[0] = '\0';  // No snippet provided
    }

    /* Process double-tap snippet with escape sequence conversion */
    if (parts[2]) {
        snippet_config_process_escapes(parts[2], btn->double_tap_snippet, MAX_SNIPPET_LEN);
    } else {
        btn->double_tap_snippet[0] = '\0';  // No double-tap snippet provided
    }

    return true;
}

/**
 * @brief Process escape sequences in snippet text
 *
 * Converts text escape sequences to control characters for HID keyboard.
 * Escape sequences:
 * - \n   -> 0x02 (Enter key marker)
 * - \t   -> 0x03 (Tab key marker)
 * - \e   -> 0x04 (Escape key marker)
 * - \l   -> 0x05 (Left arrow marker)
 * - \r   -> 0x06 (Right arrow marker)
 * - \u   -> 0x07 (Up arrow marker)
 * - \d   -> 0x08 (Down arrow marker)
 * - \b   -> 0x0A (Backspace marker)
 * - \del -> 0x0B (Delete key marker)
 * - \\   -> \ (literal backslash)
 * - \"   -> " (literal quote)
 *
 * Note: The control character mappings are designed to avoid conflicts
 * with normal ASCII and are handled by bt_hid_kbd_type_text().
 *
 * @param input Input string with escape sequences (e.g., "Hello\nWorld")
 * @param output Output buffer for processed string
 * @param max_len Maximum output buffer size
 * @return Number of characters written to output (excluding null terminator)
 */
int snippet_config_process_escapes(const char* input, char* output, size_t max_len) {
    size_t out_pos = 0;
    const char* p = input;

    /* Process each character, converting escape sequences */
    while (*p && out_pos < max_len - 1) {
        if (*p == '\\' && *(p+1)) {
            p++;  // Move to character after backslash

            /* Convert escape sequence to control character */
            switch (*p) {
                case 'n':  // \n -> Enter key
                    output[out_pos++] = '\x02';
                    break;
                case 't':  // \t -> Tab key
                    output[out_pos++] = '\x03';
                    break;
                case 'e':  // \e -> Escape key
                    output[out_pos++] = '\x04';
                    break;
                case 'l':  // \l -> Left arrow
                    output[out_pos++] = '\x05';
                    break;
                case 'r':  // \r -> Right arrow
                    output[out_pos++] = '\x06';
                    break;
                case 'u':  // \u -> Up arrow
                    output[out_pos++] = '\x07';
                    break;
                case 'd':  // \d -> Down arrow
                    output[out_pos++] = '\x08';
                    break;
                case 'b':  // \b -> Backspace
                    output[out_pos++] = '\x0A';
                    break;
                case '\\': // \\ -> Literal backslash
                    output[out_pos++] = '\\';
                    break;
                case '"':  // \" -> Literal quote
                    output[out_pos++] = '"';
                    break;
                default:
                    /* Check for multi-character escape: \del */
                    if (strncmp(p, "del", 3) == 0) {
                        output[out_pos++] = '\x0B';  // Delete key marker
                        p += 2;  // Skip 'e' and 'l' (loop will increment past 'd')
                    } else {
                        /* Unknown escape sequence - preserve as-is */
                        if (out_pos < max_len - 2) {
                            output[out_pos++] = '\\';
                            output[out_pos++] = *p;
                        }
                    }
                    break;
            }
            p++;
        } else {
            /* Regular character - copy as-is */
            output[out_pos++] = *p++;
        }
    }

    /* Null-terminate output */
    output[out_pos] = '\0';
    return out_pos;
}

/**
 * @brief Get button configuration by page, row, and column
 *
 * Retrieves button configuration from the 4x4 grid on a specific page.
 *
 * @param config Configuration structure
 * @param page Page number (0-3)
 * @param row Row number (0-3)
 * @param col Column number (0-3)
 * @return Pointer to button configuration, or NULL if invalid parameters
 */
const ButtonConfig* snippet_config_get_button(const snippet_config_t *config, uint8_t page, uint8_t row, uint8_t col) {
    /* Validate parameters */
    if (!config || page >= MAX_PAGES || row >= 4 || col >= 4) {
        return NULL;
    }

    /* Convert row/col to linear index (0-15) */
    uint8_t index = row * 4 + col;
    return &config->pages[page].buttons[index];
}

/**
 * @brief Get button configuration by page and linear index
 *
 * Alternative access method using linear index instead of row/column.
 *
 * @param config Configuration structure
 * @param page Page number (0-3)
 * @param index Button index (0-15)
 * @return Pointer to button configuration, or NULL if invalid parameters
 */
const ButtonConfig* snippet_config_get_button_by_index(const snippet_config_t *config, uint8_t page, uint8_t index) {
    /* Validate parameters */
    if (!config || page >= MAX_PAGES || index >= BUTTONS_PER_PAGE) {
        return NULL;
    }

    return &config->pages[page].buttons[index];
}

/**
 * @brief Check if SD card is available
 *
 * @param config Configuration structure
 * @return true if SD card successfully mounted, false otherwise
 */
bool snippet_config_is_sd_available(const snippet_config_t *config) {
    return config ? config->sd_available : false;
}

/**
 * @brief Load default snippet configuration (fallback when SD unavailable)
 *
 * Creates a 4x4 grid layout with:
 * - Row 0: 1, 2, 3, 4
 * - Row 1: 5, 6, 7, 8
 * - Row 2: 9, 0, -, =
 * - Row 3: +, *, /, .
 *
 * This matches a calculator-style layout in a 4x4 grid.
 *
 * @param config Configuration structure to populate with defaults
 */
static void load_defaults(snippet_config_t *config) {
    if (!config) return;

    /* Define default 4x4 layout */
    const char *labels[16] = {
        "1", "2", "3", "4",     // Row 0
        "5", "6", "7", "8",     // Row 1
        "9", "0", "-", "=",     // Row 2
        "+", "*", "/", "."      // Row 3
    };

    /* Page 1: Create calculator-style keyboard layout */
    for (int i = 0; i < BUTTONS_PER_PAGE; i++) {
        strcpy(config->pages[0].buttons[i].label, labels[i]);
        strcpy(config->pages[0].buttons[i].snippet, labels[i]);
        config->pages[0].buttons[i].double_tap_snippet[0] = '\0';  // No double-tap action
    }

    /* Pages 2-4: Initialize all buttons as empty */
    for (int page = 1; page < MAX_PAGES; page++) {
        for (int i = 0; i < BUTTONS_PER_PAGE; i++) {
            config->pages[page].buttons[i].label[0] = '\0';
            config->pages[page].buttons[i].snippet[0] = '\0';
            config->pages[page].buttons[i].double_tap_snippet[0] = '\0';
        }
    }

    ESP_LOGI(TAG, "Default configuration loaded (calculator layout on Page 1)");
}
