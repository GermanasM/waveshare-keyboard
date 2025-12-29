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
#include <sys/stat.h>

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
    
    /* Directory listing disabled to reduce log verbosity */
    /* Uncomment below for debugging SD card file structure:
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
    */

    /* Build full path to configuration file */
    char filepath[128];
    snprintf(filepath, sizeof(filepath), "%s%s", config->mount_point, CONFIG_FILENAME);

    /* Open configuration file for reading */
    FILE *file = fopen(filepath, "r");
    if (!file) {
        ESP_LOGE(TAG, "Failed to open %s - file not found or cannot read", filepath);
        ESP_LOGW(TAG, "Expected file: %s", CONFIG_FILENAME);
        return false;
    }
    ESP_LOGI(TAG, "Loading configuration from %s", CONFIG_FILENAME);

    /* Parser state */
    int current_page = -1;      // Current page being parsed (-1 = no page yet)
    int button_index = 0;       // Button index within current page (0-19)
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

        /* Check for brightness: [BRIGHTNESS X] */
        if (strncmp(trimmed, "[BRIGHTNESS ", 12) == 0) {
            char *brightness_str = trimmed + 12;
            // Remove trailing ]
            char *end = strchr(brightness_str, ']');
            if (end) *end = '\0';

            // Parse brightness value (0-100)
            int brightness = atoi(brightness_str);
            if (brightness >= 0 && brightness <= 100) {
                config->brightness = (uint8_t)brightness;
                ESP_LOGI(TAG, "Brightness set to: %d%%", brightness);
            } else {
                ESP_LOGW(TAG, "Invalid brightness value: %s (must be 0-100), using default 100", brightness_str);
            }
            continue;
        }

        /* Check for sleep timeout: [SLEEP X] */
        if (strncmp(trimmed, "[SLEEP ", 7) == 0) {
            char *sleep_str = trimmed + 7;
            // Remove trailing ]
            char *end = strchr(sleep_str, ']');
            if (end) *end = '\0';

            // Parse sleep timeout value (0=disabled, or 5/10/15 minutes)
            int sleep_timeout = atoi(sleep_str);
            if (sleep_timeout == 0 || sleep_timeout == 5 || sleep_timeout == 10 || sleep_timeout == 15) {
                config->sleep_timeout = (uint8_t)sleep_timeout;
                if (sleep_timeout == 0) {
                    ESP_LOGI(TAG, "Screen sleep disabled");
                } else {
                    ESP_LOGI(TAG, "Screen sleep timeout set to: %d minutes", sleep_timeout);
                }
            } else {
                ESP_LOGW(TAG, "Invalid sleep timeout: %s (must be 0, 5, 10, or 15), using default 0 (disabled)", sleep_str);
            }
            continue;
        }

        /* Check for secondary action mode: [SECONDARY_ACTION X] */
        if (strncmp(trimmed, "[SECONDARY_ACTION ", 18) == 0) {
            char *mode_name = trimmed + 18;
            // Remove trailing ]
            char *end = strchr(mode_name, ']');
            if (end) *end = '\0';

            // Parse mode name
            if (strcmp(mode_name, "DOUBLE_TAP") == 0 || strcmp(mode_name, "DOUBLE-TAP") == 0 || strcmp(mode_name, "0") == 0) {
                config->secondary_action_mode = SECONDARY_ACTION_DOUBLE_TAP;
                ESP_LOGI(TAG, "Secondary action mode set to: DOUBLE_TAP");
            } else if (strcmp(mode_name, "LONG_PRESS") == 0 || strcmp(mode_name, "LONG-PRESS") == 0 || strcmp(mode_name, "1") == 0) {
                config->secondary_action_mode = SECONDARY_ACTION_LONG_PRESS;
                ESP_LOGI(TAG, "Secondary action mode set to: LONG_PRESS");
            } else {
                ESP_LOGW(TAG, "Unknown secondary action mode: %s, using default DOUBLE_TAP", mode_name);
            }
            continue;
        }

        /* Check for theme marker: [THEME X] */
        if (strncmp(trimmed, "[THEME ", 7) == 0) {
            char *theme_name = trimmed + 7;
            // Remove trailing ]
            char *end = strchr(theme_name, ']');
            if (end) *end = '\0';

            // Parse theme name or number
            if (strcmp(theme_name, "BLUE") == 0 || strcmp(theme_name, "0") == 0) {
                config->theme = THEME_BLUE;
                ESP_LOGI(TAG, "Theme set to: BLUE");
            } else if (strcmp(theme_name, "GREEN") == 0 || strcmp(theme_name, "1") == 0) {
                config->theme = THEME_GREEN;
                ESP_LOGI(TAG, "Theme set to: GREEN");
            } else if (strcmp(theme_name, "ORANGE") == 0 || strcmp(theme_name, "2") == 0) {
                config->theme = THEME_ORANGE;
                ESP_LOGI(TAG, "Theme set to: ORANGE");
            } else if (strcmp(theme_name, "PURPLE") == 0 || strcmp(theme_name, "3") == 0) {
                config->theme = THEME_PURPLE;
                ESP_LOGI(TAG, "Theme set to: PURPLE");
            } else if (strcmp(theme_name, "RED") == 0 || strcmp(theme_name, "4") == 0) {
                config->theme = THEME_RED;
                ESP_LOGI(TAG, "Theme set to: RED");
            } else if (strcmp(theme_name, "TEAL") == 0 || strcmp(theme_name, "5") == 0) {
                config->theme = THEME_TEAL;
                ESP_LOGI(TAG, "Theme set to: TEAL");
            } else if (strcmp(theme_name, "CUSTOM") == 0 || strcmp(theme_name, "6") == 0) {
                config->theme = THEME_CUSTOM;
                ESP_LOGI(TAG, "Theme set to: CUSTOM");
            } else {
                ESP_LOGW(TAG, "Unknown theme: %s, using default BLUE", theme_name);
            }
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
            parse_line(trimmed, &config->pages[current_page].buttons[button_index]);
            button_index++;  // Always move to next button slot (even if parse failed - maintains grid position)
        }
    }

    fclose(file);
    ESP_LOGI(TAG, "Configuration loaded successfully");
    return true;
}

/**
 * @brief Parse a single button configuration line
 *
 * Expected format: "Label";"Snippet";"Double-tap snippet";"BG_COLOR";"TEXT_COLOR"
 * - Label, snippet, double-tap are quoted strings (required: at least label)
 * - BG_COLOR and TEXT_COLOR are optional hex color values (RRGGBB)
 * - Colors can be specified as hex strings like "2196F3" or "0xFF9800"
 * - If colors omitted, theme colors are used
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

    /* Array to hold pointers to the five parts: label, snippet, double-tap, bg_color, text_color */
    char* parts[5] = {NULL, NULL, NULL, NULL, NULL};
    int part_idx = 0;
    char* p = temp;

    /* Parse up to 5 quoted strings */
    while (*p && part_idx < 5) {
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

    /* Parse optional background color (hex string like "2196F3" or "0xFF9800") */
    if (parts[3] && parts[3][0] != '\0') {
        char* color_str = parts[3];
        // Skip "0x" or "0X" prefix if present
        if (color_str[0] == '0' && (color_str[1] == 'x' || color_str[1] == 'X')) {
            color_str += 2;
        }
        // Convert hex string to uint32_t
        btn->bg_color = strtoul(color_str, NULL, 16);
    } else {
        btn->bg_color = 0;  // Use theme color
    }

    /* Parse optional text color (hex string like "FFFFFF" or "0x000000") */
    if (parts[4] && parts[4][0] != '\0') {
        char* color_str = parts[4];
        // Skip "0x" or "0X" prefix if present
        if (color_str[0] == '0' && (color_str[1] == 'x' || color_str[1] == 'X')) {
            color_str += 2;
        }
        // Convert hex string to uint32_t
        btn->text_color = strtoul(color_str, NULL, 16);
    } else {
        btn->text_color = 0;  // Auto-calculate based on background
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
 * Retrieves button configuration from the 5x4 grid on a specific page.
 *
 * @param config Configuration structure
 * @param page Page number (0-3)
 * @param row Row number (0-4)
 * @param col Column number (0-3)
 * @return Pointer to button configuration, or NULL if invalid parameters
 */
const ButtonConfig* snippet_config_get_button(const snippet_config_t *config, uint8_t page, uint8_t row, uint8_t col) {
    /* Validate parameters */
    if (!config || page >= MAX_PAGES || row >= 5 || col >= 4) {
        return NULL;
    }

    /* Convert row/col to linear index (0-19 for 5x4 grid) */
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

    /* Define default 5x4 layout */
    const char *labels[20] = {
        "1", "2", "3", "4",     // Row 0
        "5", "6", "7", "8",     // Row 1
        "9", "0", "-", "=",     // Row 2
        "+", "*", "/", ".",     // Row 3
        "(", ")", "[", "]"      // Row 4 - new row with brackets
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

    /* Initialize default theme and colors */
    config->theme = THEME_BLUE;
    config->bg_color = 0xF0F0F0;  // Light gray background
    config->nav_active_color = 0x2196F3;  // Blue
    config->nav_inactive_color = 0xBBBBBB;  // Light gray
    config->secondary_action_mode = SECONDARY_ACTION_DOUBLE_TAP;  // Default to double-tap
    config->brightness = 100;  // Default to 100% brightness
    config->sleep_timeout = 0;  // Default to disabled (no sleep)

    /* Initialize default button colors (0 = use theme) */
    for (int page = 0; page < MAX_PAGES; page++) {
        for (int i = 0; i < BUTTONS_PER_PAGE; i++) {
            config->pages[page].buttons[i].bg_color = 0;  // Use theme
            config->pages[page].buttons[i].text_color = 0;  // Auto based on bg
        }
    }

    ESP_LOGI(TAG, "Default configuration loaded (calculator layout on Page 1)");
}

/**
 * @brief Color theme definitions
 * Each theme provides 5 colors for the 5 rows of buttons
 */
static const uint32_t theme_colors[THEME_COUNT][5] = {
    // THEME_BLUE - Professional blue gradient
    {0x2196F3, 0x42A5F5, 0x64B5F6, 0x90CAF9, 0xBBDEFB},
    // THEME_GREEN - Nature green gradient
    {0x4CAF50, 0x66BB6A, 0x81C784, 0xA5D6A7, 0xC8E6C9},
    // THEME_ORANGE - Warm orange gradient
    {0xFF9800, 0xFFA726, 0xFFB74D, 0xFFCC80, 0xFFE0B2},
    // THEME_PURPLE - Royal purple gradient
    {0x9C27B0, 0xAB47BC, 0xBA68C8, 0xCE93D8, 0xE1BEE7},
    // THEME_RED - Bold red gradient
    {0xF44336, 0xE57373, 0xEF5350, 0xEF9A9A, 0xFFCDD2},
    // THEME_TEAL - Modern teal gradient
    {0x009688, 0x26A69A, 0x4DB6AC, 0x80CBC4, 0xB2DFDB},
    // THEME_CUSTOM - Will use button-specific colors
    {0x607D8B, 0x78909C, 0x90A4AE, 0xB0BEC5, 0xCFD8DC}
};

/**
 * @brief Get theme color for a button row
 *
 * Returns the appropriate color from the selected theme for the given row.
 *
 * @param config Configuration structure
 * @param row Button row (0-4)
 * @return RGB color value (0xRRGGBB)
 */
uint32_t snippet_config_get_theme_color(const snippet_config_t *config, uint8_t row) {
    if (!config || row >= 5) {
        return 0x2196F3;  // Default blue
    }

    ColorTheme theme = config->theme;
    if (theme >= THEME_COUNT) {
        theme = THEME_BLUE;
    }

    return theme_colors[theme][row];
}

/**
 * @brief Calculate text color based on background brightness
 *
 * Uses luminance formula to determine if background is light or dark,
 * then returns white or black text for optimal contrast.
 *
 * Luminance formula: Y = 0.299*R + 0.587*G + 0.114*B
 *
 * @param bg_color Background color (0xRRGGBB)
 * @return Text color (0xFFFFFF for white, 0x000000 for black)
 */
uint32_t snippet_config_get_auto_text_color(uint32_t bg_color) {
    // Extract RGB components
    uint8_t r = (bg_color >> 16) & 0xFF;
    uint8_t g = (bg_color >> 8) & 0xFF;
    uint8_t b = bg_color & 0xFF;

    // Calculate perceived brightness (0-255)
    // Using standard luminance formula
    uint32_t brightness = (299 * r + 587 * g + 114 * b) / 1000;

    // Return white text for dark backgrounds, black for light backgrounds
    return (brightness < 128) ? 0xFFFFFF : 0x000000;
}

/**
 * @brief Check if SD card is still present and accessible
 *
 * Attempts to read card information to verify the card is still physically
 * present and responsive. This is used for hot-swap detection.
 *
 * @param config Configuration structure
 * @return true if card is present and responsive, false otherwise
 */
bool snippet_config_check_card_present(snippet_config_t *config) {
    if (!config || !config->sd_available || !config->card) {
        return false;
    }

    // Try to access the filesystem - if this fails, card was likely removed
    // Attempt to stat the mount point directory
    struct stat st;
    char test_path[64];
    snprintf(test_path, sizeof(test_path), "%s", config->mount_point);

    if (stat(test_path, &st) != 0) {
        return false;  // Can't access mount point - card likely removed
    }

    return true;  // Card is present and accessible
}

/**
 * @brief Reload configuration from SD card (hot-swap support)
 *
 * This function unmounts and remounts the SD card, then reloads the
 * configuration. Use this after detecting card removal/insertion.
 *
 * @param config Configuration structure
 * @param spi_config SPI pin configuration
 * @return true if reload successful, false if card not available
 */
bool snippet_config_reload(snippet_config_t *config, const sd_spi_config_t *spi_config) {
    if (!config || !spi_config) {
        return false;
    }

    ESP_LOGI(TAG, "Reloading configuration from SD card...");

    // Unmount if currently mounted
    if (config->sd_available && config->card) {
        esp_vfs_fat_sdcard_unmount(config->mount_point, config->card);
        spi_bus_free(config->card->host.slot);
        config->sd_available = false;
        config->card = NULL;
        ESP_LOGI(TAG, "Previous SD card unmounted");
    }

    // Try to re-initialize SD card and reload config
    return snippet_config_init(config, spi_config, config->mount_point);
}
