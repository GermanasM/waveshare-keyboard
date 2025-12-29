/**
 * @file bt_hid_kbd.c
 * @brief Bluetooth Low Energy (BLE) HID Keyboard Implementation
 *
 * Implements a wireless keyboard over BLE using ESP-IDF's BLE HID API.
 * Uses extended advertising with legacy mode for maximum compatibility.
 *
 * Key features:
 * - BLE HID keyboard profile (standard boot keyboard)
 * - Extended advertising with HID Service UUID (0x1812)
 * - Security with bonding support
 * - Full ASCII + special keys support (arrows, Tab, Esc, etc.)
 * - Runs on CPU0 (I/O core) for optimal performance
 *
 * Hardware: ESP32-S3 (BLE only, no Classic Bluetooth)
 */

#include <string.h>
#include "esp_log.h"
#include "esp_check.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gatts_api.h"
#include "esp_gap_ble_api.h"
#include "esp_hidd.h"
#include "esp_hid_common.h"
#include "esp_task_wdt.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"

#include "bt_hid_kbd.h"

static const char *TAG = "bt_hid_kbd";

/**
 * Typing speed configuration (milliseconds)
 * Delays between key press/release to ensure receiving app can process input
 * Reduced for faster form filling - increase if characters are being dropped
 */
#define KEY_PRESS_DELAY_MS   10   // Delay while key is held down
#define KEY_RELEASE_DELAY_MS 10   // Delay after key is released (total: 20ms per char)

/**
 * HID keyboard report descriptor (standard USB boot keyboard format)
 *
 * Report format (8 bytes):
 * - Byte 0: Modifier keys (Ctrl, Shift, Alt, GUI) - bit field
 * - Byte 1: Reserved (always 0)
 * - Bytes 2-7: Up to 6 simultaneous key presses (HID usage IDs)
 */
static const uint8_t hid_descriptor_kb[] = {
    0x05, 0x01,        // Usage Page (Generic Desktop)
    0x09, 0x06,        // Usage (Keyboard)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x01,        //   Report ID (1)
    0x05, 0x07,        //   Usage Page (Key Codes)
    0x19, 0xE0,        //   Usage Minimum (224)
    0x29, 0xE7,        //   Usage Maximum (231)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x01,        //   Logical Maximum (1)
    0x75, 0x01,        //   Report Size (1)
    0x95, 0x08,        //   Report Count (8)
    0x81, 0x02,        //   Input (Data, Variable, Absolute) - Modifier byte
    0x95, 0x01,        //   Report Count (1)
    0x75, 0x08,        //   Report Size (8)
    0x81, 0x01,        //   Input (Constant) - Reserved byte
    0x95, 0x06,        //   Report Count (6)
    0x75, 0x08,        //   Report Size (8)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x65,        //   Logical Maximum (101)
    0x05, 0x07,        //   Usage Page (Key Codes)
    0x19, 0x00,        //   Usage Minimum (0)
    0x29, 0x65,        //   Usage Maximum (101)
    0x81, 0x00,        //   Input (Data, Array) - Key array
    0xC0               // End Collection
};

/* HID keyboard report structure */
typedef struct {
    uint8_t modifier;
    uint8_t reserved;
    uint8_t keys[6];
} kbd_report_t;

/* HID keycodes (standard USB HID keyboard) */
#define HID_KEY_A           0x04
#define HID_KEY_0           0x27
#define HID_KEY_1           0x1E
#define HID_KEY_ENTER       0x28
#define HID_KEY_ESC         0x29
#define HID_KEY_BACKSPACE   0x2A
#define HID_KEY_TAB         0x2B
#define HID_KEY_SPACE       0x2C
#define HID_KEY_MINUS       0x2D
#define HID_KEY_EQUAL       0x2E
#define HID_KEY_LEFTBRACE   0x2F
#define HID_KEY_RIGHTBRACE  0x30
#define HID_KEY_BACKSLASH   0x31
#define HID_KEY_SEMICOLON   0x33
#define HID_KEY_APOSTROPHE  0x34
#define HID_KEY_GRAVE       0x35
#define HID_KEY_COMMA       0x36
#define HID_KEY_PERIOD      0x37
#define HID_KEY_SLASH       0x38
#define HID_KEY_DELETE      0x4C
#define HID_KEY_RIGHT       0x4F
#define HID_KEY_LEFT        0x50
#define HID_KEY_DOWN        0x51
#define HID_KEY_UP          0x52

#define HID_MOD_LEFT_CTRL   0x01
#define HID_MOD_LEFT_SHIFT  0x02
#define HID_MOD_LEFT_ALT    0x04
#define HID_MOD_LEFT_GUI    0x08
#define HID_MOD_RIGHT_CTRL  0x10
#define HID_MOD_RIGHT_SHIFT 0x20
#define HID_MOD_RIGHT_ALT   0x40
#define HID_MOD_RIGHT_GUI   0x80

/**
 * Global state
 * - hid_dev: HID device handle, set when connected
 * - bt_connected: Connection status flag (volatile for ISR safety)
 */
static esp_hidd_dev_t *hid_dev = NULL;
static volatile bool bt_connected = false;

/**
 * BLE extended advertising configuration
 *
 * Uses legacy ADV_IND mode for maximum compatibility with all devices.
 * This is the standard BLE 4.x advertising that works with Mac, iOS, Windows, etc.
 *
 * Advertising interval: 20-40ms (fast advertising for quick discovery)
 */
#define ADV_INSTANCE 0

static esp_ble_gap_ext_adv_params_t adv_params = {
    .type = ESP_BLE_GAP_SET_EXT_ADV_PROP_LEGACY_IND,  // ADV_IND: connectable + scannable (standard legacy advertising)
    .interval_min = 0x20,  // 20ms
    .interval_max = 0x40,  // 40ms
    .channel_map = ADV_CHNL_ALL,
    .filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY,
    .primary_phy = ESP_BLE_GAP_PHY_1M,
    .max_skip = 0,
    .secondary_phy = ESP_BLE_GAP_PHY_1M,
    .sid = 0,
    .scan_req_notif = false,
    .own_addr_type = BLE_ADDR_TYPE_PUBLIC,
    .tx_power = EXT_ADV_TX_PWR_NO_PREFERENCE,
};

/**
 * @brief HID device event callback
 *
 * Handles HID-specific events like connection, disconnection, protocol mode changes.
 * Updates global connection state and device handle.
 *
 * @param handler_args Not used
 * @param base Event base (ESP_HIDD_EVENTS)
 * @param id Event ID (ESP_HIDD_*_EVENT)
 * @param event_data Event-specific data
 */
static void hidd_event_callback(void *handler_args, esp_event_base_t base, int32_t id, void *event_data)
{
    esp_hidd_event_t event = (esp_hidd_event_t)id;
    esp_hidd_event_data_t *param = (esp_hidd_event_data_t *)event_data;

    switch (event) {
    case ESP_HIDD_START_EVENT:
        ESP_LOGI(TAG, "HID device started");
        break;
    case ESP_HIDD_CONNECT_EVENT:
        /* Connection established - save device handle and set flag */
        ESP_LOGI(TAG, "*** BLUETOOTH HID CONNECTED ***");
        bt_connected = true;
        hid_dev = param->connect.dev;
        break;
    case ESP_HIDD_PROTOCOL_MODE_EVENT:
        /* Host selected protocol mode (BOOT or REPORT) */
        ESP_LOGI(TAG, "Protocol mode: %s", param->protocol_mode.protocol_mode ? "REPORT" : "BOOT");
        break;
    case ESP_HIDD_DISCONNECT_EVENT:
        /* Connection lost - clear state */
        ESP_LOGW(TAG, "*** BLUETOOTH HID DISCONNECTED *** (reason: 0x%02x)", param->disconnect.reason);
        bt_connected = false;
        hid_dev = NULL;
        break;
    case ESP_HIDD_STOP_EVENT:
        ESP_LOGI(TAG, "HID device stopped");
        break;
    default:
        break;
    }
}

/**
 * @brief BLE GAP (Generic Access Profile) event handler
 *
 * Handles BLE advertising and connection events.
 * Logs status of advertising setup and start.
 *
 * @param event GAP event type
 * @param param Event parameters
 */
static void gap_event_handler(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param)
{
    switch (event) {
    case ESP_GAP_BLE_EXT_ADV_SET_PARAMS_COMPLETE_EVT:
        ESP_LOGI(TAG, "BLE EXT_ADV_SET_PARAMS_COMPLETE, status %d", param->ext_adv_set_params.status);
        break;
    case ESP_GAP_BLE_EXT_ADV_DATA_SET_COMPLETE_EVT:
        ESP_LOGI(TAG, "BLE EXT_ADV_DATA_SET_COMPLETE, status %d", param->ext_adv_data_set.status);
        break;
    case ESP_GAP_BLE_EXT_SCAN_RSP_DATA_SET_COMPLETE_EVT:
        ESP_LOGI(TAG, "BLE EXT_SCAN_RSP_DATA_SET_COMPLETE, status %d", param->scan_rsp_set.status);
        break;
    case ESP_GAP_BLE_EXT_ADV_START_COMPLETE_EVT:
        ESP_LOGI(TAG, "BLE EXT_ADV_START_COMPLETE, status %d", param->ext_adv_start.status);
        if (param->ext_adv_start.status == ESP_BT_STATUS_SUCCESS) {
            ESP_LOGI(TAG, "*** BLE ADVERTISING STARTED ***");
        }
        break;
    case ESP_GAP_BLE_EXT_ADV_STOP_COMPLETE_EVT:
        ESP_LOGI(TAG, "BLE EXT_ADV_STOP_COMPLETE, status %d", param->ext_adv_stop.status);
        break;
    case ESP_GAP_BLE_UPDATE_CONN_PARAMS_EVT:
        ESP_LOGI(TAG, "BLE connection params updated: interval=%d-%d, latency=%d, timeout=%d, status=%d",
                 param->update_conn_params.min_int, param->update_conn_params.max_int,
                 param->update_conn_params.latency, param->update_conn_params.timeout,
                 param->update_conn_params.status);
        break;
    default:
        break;
    }
}

/* ========================================================================
 * PUBLIC API IMPLEMENTATION
 * ======================================================================== */

/**
 * @brief Initialize Bluetooth HID keyboard subsystem
 *
 * Initialization sequence:
 * 1. Initialize and enable BLE controller (ESP32-S3 BLE-only mode)
 * 2. Initialize and enable Bluedroid stack
 * 3. Register GATT server and GAP callbacks
 * 4. Set security parameters for pairing
 * 5. Initialize HID device service
 * 6. Configure and start BLE advertising with HID Service UUID
 *
 * @return ESP_OK on success, ESP error code on failure
 */
esp_err_t bt_hid_kbd_init(void)
{
    esp_err_t ret;

    ESP_LOGI(TAG, "Init Bluetooth HID Keyboard");

    /* Step 1: Initialize BLE controller (ESP32-S3 only supports BLE, not Classic BT) */
    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ret = esp_bt_controller_init(&bt_cfg);
    ESP_RETURN_ON_ERROR(ret, TAG, "BT controller init failed");

    /* Enable controller in BLE-only mode */
    ret = esp_bt_controller_enable(ESP_BT_MODE_BLE);
    ESP_RETURN_ON_ERROR(ret, TAG, "BT controller enable failed");

    /* Step 2: Initialize Bluedroid Bluetooth stack */
    ret = esp_bluedroid_init();
    ESP_RETURN_ON_ERROR(ret, TAG, "Bluedroid init failed");

    ret = esp_bluedroid_enable();
    ESP_RETURN_ON_ERROR(ret, TAG, "Bluedroid enable failed");

    /* Step 3: Register GATT server callback (required before HIDD init) */
    ret = esp_ble_gatts_register_callback(esp_hidd_gatts_event_handler);
    ESP_RETURN_ON_ERROR(ret, TAG, "GATTS register callback failed");

    /* Prepare HID device configuration */
    esp_hid_raw_report_map_t report_maps[] = {
        {
            .data = hid_descriptor_kb,
            .len = sizeof(hid_descriptor_kb)
        },
    };

    esp_hid_device_config_t hidd_config = {
        .vendor_id = 0x16C0,
        .product_id = 0x05DF,
        .version = 0x0100,
        .device_name = "ESP32-S3 LVGL Keyboard",
        .manufacturer_name = "Espressif",
        .serial_number = "123456",
        .report_maps = report_maps,
        .report_maps_len = 1
    };

    /* Initialize HID device using BLE transport */
    ret = esp_hidd_dev_init(&hidd_config, ESP_HID_TRANSPORT_BLE, hidd_event_callback, &hid_dev);
    ESP_RETURN_ON_ERROR(ret, TAG, "HIDD init failed");

    /* Register GAP callback for BLE advertising events */
    ret = esp_ble_gap_register_callback(gap_event_handler);
    ESP_RETURN_ON_ERROR(ret, TAG, "GAP callback registration failed");

    /* Set security parameters for pairing */
    esp_ble_auth_req_t auth_req = ESP_LE_AUTH_REQ_SC_MITM_BOND;  // Secure connections with bonding
    esp_ble_io_cap_t iocap = ESP_IO_CAP_NONE;  // No display, no input (just works pairing)
    uint8_t key_size = 16;  // Maximum encryption key size
    uint8_t init_key = ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK;
    uint8_t rsp_key = ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK;
    uint8_t auth_option = ESP_BLE_ONLY_ACCEPT_SPECIFIED_AUTH_DISABLE;
    uint8_t oob_support = ESP_BLE_OOB_DISABLE;

    esp_ble_gap_set_security_param(ESP_BLE_SM_AUTHEN_REQ_MODE, &auth_req, sizeof(uint8_t));
    esp_ble_gap_set_security_param(ESP_BLE_SM_IOCAP_MODE, &iocap, sizeof(uint8_t));
    esp_ble_gap_set_security_param(ESP_BLE_SM_MAX_KEY_SIZE, &key_size, sizeof(uint8_t));
    esp_ble_gap_set_security_param(ESP_BLE_SM_ONLY_ACCEPT_SPECIFIED_SEC_AUTH, &auth_option, sizeof(uint8_t));
    esp_ble_gap_set_security_param(ESP_BLE_SM_OOB_SUPPORT, &oob_support, sizeof(uint8_t));
    esp_ble_gap_set_security_param(ESP_BLE_SM_SET_INIT_KEY, &init_key, sizeof(uint8_t));
    esp_ble_gap_set_security_param(ESP_BLE_SM_SET_RSP_KEY, &rsp_key, sizeof(uint8_t));

    ESP_LOGI(TAG, "BLE security configured for pairing");

    /* Set extended advertising parameters */
    ret = esp_ble_gap_ext_adv_set_params(ADV_INSTANCE, &adv_params);
    ESP_RETURN_ON_ERROR(ret, TAG, "Set advertising params failed");

    /* Build and set advertising data (HID keyboard appearance + device name) */
    uint8_t adv_data[64];
    uint8_t adv_len = 0;

    // Flags: General discoverable + BR/EDR not supported
    adv_data[adv_len++] = 0x02; // Length
    adv_data[adv_len++] = 0x01; // Type: Flags
    adv_data[adv_len++] = 0x06; // Value: General discoverable, BR/EDR not supported

    // 16-bit Service UUIDs: HID Service (0x1812)
    adv_data[adv_len++] = 0x03; // Length
    adv_data[adv_len++] = 0x03; // Type: Complete list of 16-bit Service UUIDs
    adv_data[adv_len++] = 0x12; // HID Service UUID (low byte)
    adv_data[adv_len++] = 0x18; // HID Service UUID (high byte)

    // Appearance: Keyboard (0x03C1)
    adv_data[adv_len++] = 0x03; // Length
    adv_data[adv_len++] = 0x19; // Type: Appearance
    adv_data[adv_len++] = 0xC1; // Keyboard (low byte)
    adv_data[adv_len++] = 0x03; // Keyboard (high byte)

    // Shortened local name (to fit in 31 bytes advertising packet)
    const char *short_name = "ESP32 Keyboard";
    uint8_t short_name_len = strlen(short_name);
    adv_data[adv_len++] = short_name_len + 1; // Length
    adv_data[adv_len++] = 0x08; // Type: Shortened local name
    memcpy(&adv_data[adv_len], short_name, short_name_len);
    adv_len += short_name_len;

    ret = esp_ble_gap_config_ext_adv_data_raw(ADV_INSTANCE, adv_len, adv_data);
    ESP_RETURN_ON_ERROR(ret, TAG, "Set advertising data failed");

    /* Build and set scan response data (complete device name) */
    uint8_t scan_rsp_data[64];
    uint8_t scan_rsp_len = 0;

    // Complete local name in scan response
    uint8_t name_len = strlen(hidd_config.device_name);
    scan_rsp_data[scan_rsp_len++] = name_len + 1;
    scan_rsp_data[scan_rsp_len++] = 0x09; // Type: Complete local name
    memcpy(&scan_rsp_data[scan_rsp_len], hidd_config.device_name, name_len);
    scan_rsp_len += name_len;

    ret = esp_ble_gap_config_ext_scan_rsp_data_raw(ADV_INSTANCE, scan_rsp_len, scan_rsp_data);
    ESP_RETURN_ON_ERROR(ret, TAG, "Set scan response data failed");

    /* Start advertising */
    esp_ble_gap_ext_adv_t ext_adv = {ADV_INSTANCE, 0, 0};
    ret = esp_ble_gap_ext_adv_start(1, &ext_adv);
    ESP_RETURN_ON_ERROR(ret, TAG, "Start advertising failed");

    ESP_LOGI(TAG, "Bluetooth HID Keyboard initialized");
    ESP_LOGI(TAG, "Device name: %s", hidd_config.device_name);
    ESP_LOGI(TAG, "Starting BLE advertising...");

    return ESP_OK;
}

/**
 * @brief Check if Bluetooth HID keyboard is currently connected
 *
 * Tests both the connection flag and device handle validity.
 *
 * @return true if connected to a host device (Mac, PC, phone, etc.)
 *         false if not connected or device not initialized
 */
bool bt_hid_kbd_is_connected(void)
{
    return bt_connected && hid_dev != NULL;
}

/* ========================================================================
 * KEYSTROKE SENDING FUNCTIONS
 * ======================================================================== */

/**
 * @brief Send a single keystroke (key press + release)
 *
 * Sends an HID keyboard report with the specified keycode and modifiers,
 * then sends an all-zeros report to release the key.
 * Each report is followed by a 12ms delay for proper timing.
 *
 * Only sends if currently connected to a host device.
 *
 * @param keycode HID keycode (e.g., HID_KEY_A, HID_KEY_ENTER)
 * @param modifier Modifier bitmask (e.g., HID_MOD_LEFT_SHIFT for uppercase)
 */
static void send_key(uint8_t keycode, uint8_t modifier)
{
    /* Verify connection before sending */
    if (!bt_connected || !hid_dev) return;

    /* Build HID keyboard report with keycode and modifier */
    kbd_report_t report = {0};
    report.modifier = modifier;
    report.keys[0] = keycode;

    /* Send key press event */
    esp_hidd_dev_input_set(hid_dev, 0, 1, (uint8_t *)&report, sizeof(report));
    vTaskDelay(pdMS_TO_TICKS(KEY_PRESS_DELAY_MS));

    /* Send key release event (all zeros = no keys pressed) */
    memset(&report, 0, sizeof(report));
    esp_hidd_dev_input_set(hid_dev, 0, 1, (uint8_t *)&report, sizeof(report));
    vTaskDelay(pdMS_TO_TICKS(KEY_RELEASE_DELAY_MS));
}

/**
 * @brief Send a single ENTER key press
 *
 * Convenience function to send Enter/Return keystroke.
 * Only sends if currently connected to a host device.
 */
void bt_hid_kbd_press_enter(void)
{
    if (!bt_connected) return;
    send_key(HID_KEY_ENTER, 0);
}

/**
 * @brief Type a complete text string via BLE HID keyboard
 *
 * Processes each character in the string and sends appropriate HID keycodes.
 * Automatically handles:
 * - ASCII letters (a-z, A-Z) with Shift modifier for uppercase
 * - Numbers (0-9)
 * - Special characters (!@#$%^&*()_+-=[]{}|\;:'",.<>/?) with Shift as needed
 * - Control characters from SD config escape sequences:
 *   \x02 = Enter, \x03 = Tab, \x04 = Esc
 *   \x05 = Left Arrow, \x06 = Right Arrow
 *   \x07 = Up Arrow, \x08 = Down Arrow
 *   \x0A = Backspace, \x0B = Delete
 * - Standard escape sequences: \n (Enter), \t (Tab)
 *
 * Each keystroke includes a 100ms delay (50ms press + 50ms release) for proper timing.
 * Slower typing speed prevents forms from dropping characters.
 * Only sends if currently connected to a host device.
 *
 * @param s Null-terminated string to type (may contain escape sequences)
 */
void bt_hid_kbd_type_text(const char *s)
{
    /* Verify connection and valid string pointer */
    if (!bt_connected || !hid_dev || !s) return;

    /* Process each character in the string */
    while (*s) {
        /* Feed watchdog to prevent reset during long snippets */
        esp_task_wdt_reset();

        char c = *s++;
        uint8_t keycode = 0;  // HID keycode to send (0 = skip character)
        uint8_t mod = 0;      // Modifier bitmask (0 = no modifiers)

        /* ================================================================
         * MODIFIER KEY SEQUENCES
         * @key = Ctrl+Alt+key (Windows Word comment: @m)
         * ^key = Ctrl+key
         * #key = Shift+key (letters only)
         * Process before other character handling
         * ================================================================ */
        if (c == '@' && *s) {
            /* Ctrl+Alt+key combination (Windows) */
            char next = *s++;
            mod = HID_MOD_LEFT_CTRL | HID_MOD_LEFT_ALT;
            if (next >= 'a' && next <= 'z') {
                keycode = HID_KEY_A + (next - 'a');
            } else if (next >= 'A' && next <= 'Z') {
                keycode = HID_KEY_A + (next - 'A');
            }
            if (keycode) {
                send_key(keycode, mod);
            }
            continue;  // Skip normal processing
        } else if (c == '^' && *s) {
            /* Ctrl+key combination */
            char next = *s++;
            mod = HID_MOD_LEFT_CTRL;
            if (next >= 'a' && next <= 'z') {
                keycode = HID_KEY_A + (next - 'a');
            } else if (next >= 'A' && next <= 'Z') {
                keycode = HID_KEY_A + (next - 'A');
            }
            if (keycode) {
                send_key(keycode, mod);
            }
            continue;  // Skip normal processing
        } else if (c == '#' && *s && (*s >= 'a' && *s <= 'z')) {
            /* Shift+key combination (for letters only, to avoid conflict with # character) */
            char next = *s++;
            keycode = HID_KEY_A + (next - 'a');
            mod = HID_MOD_LEFT_SHIFT;
            send_key(keycode, mod);
            continue;  // Skip normal processing
        }

        /* ================================================================
         * SPECIAL CONTROL CHARACTERS (from SD config escape sequences)
         * These use non-printable ASCII codes as markers
         * ================================================================ */
        if (c == '\x02') {          // Enter (converted from \n in sd_config)
            keycode = HID_KEY_ENTER;
        } else if (c == '\x03') {   // \t -> Tab
            keycode = HID_KEY_TAB;
        } else if (c == '\x04') {   // \e -> Escape
            keycode = HID_KEY_ESC;
        } else if (c == '\x05') {   // \l -> Left Arrow
            keycode = HID_KEY_LEFT;
        } else if (c == '\x06') {   // \r -> Right Arrow
            keycode = HID_KEY_RIGHT;
        } else if (c == '\x07') {   // \u -> Up Arrow
            keycode = HID_KEY_UP;
        } else if (c == '\x08') {   // \d -> Down Arrow (also Backspace ASCII)
            // Check if next char indicates it's actually \d (down arrow)
            // sd_config uses \x08 for down arrow
            keycode = HID_KEY_DOWN;
        } else if (c == '\x09') {   // Tab (also standard \t)
            keycode = HID_KEY_TAB;
        } else if (c == '\x0A') {   // \b -> Backspace
            keycode = HID_KEY_BACKSPACE;
        } else if (c == '\x0B') {   // \del -> Delete
            keycode = HID_KEY_DELETE;
        } else if (c == '\n') {     // Standard newline
            keycode = HID_KEY_ENTER;
        } else if (c == '\t') {     // Standard tab
            keycode = HID_KEY_TAB;

        /* ================================================================
         * LETTERS (a-z, A-Z)
         * Lowercase: direct HID keycode
         * Uppercase: same keycode + Shift modifier
         * ================================================================ */
        } else if (c >= 'a' && c <= 'z') {
            keycode = HID_KEY_A + (c - 'a');
        } else if (c >= 'A' && c <= 'Z') {
            keycode = HID_KEY_A + (c - 'A');
            mod = HID_MOD_LEFT_SHIFT;  // Shift for uppercase

        /* ================================================================
         * NUMBERS (0-9)
         * Cannot use arithmetic - number keys are not sequential in HID spec!
         * ================================================================ */
        } else if (c == '0') {
            keycode = HID_KEY_0;
        } else if (c >= '1' && c <= '9') {
            keycode = HID_KEY_1 + (c - '1');

        /* ================================================================
         * SPECIAL CHARACTERS
         * Most require Shift modifier (!, @, #, etc.)
         * ================================================================ */
        } else if (c == ' ') {
            keycode = HID_KEY_SPACE;
        } else if (c == '!') {
            keycode = HID_KEY_1;
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '@') {
            keycode = HID_KEY_1 + 1;  // '2' key (0x1F)
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '#') {
            keycode = HID_KEY_1 + 2;  // '3' key (0x20)
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '$') {
            keycode = HID_KEY_1 + 3;  // '4' key (0x21)
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '%') {
            keycode = HID_KEY_1 + 4;  // '5' key (0x22)
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '^') {
            keycode = HID_KEY_1 + 5;  // '6' key (0x23)
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '&') {
            keycode = HID_KEY_1 + 6;  // '7' key (0x24)
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '*') {
            keycode = HID_KEY_1 + 7;  // '8' key (0x25)
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '(') {
            keycode = HID_KEY_1 + 8;  // '9' key (0x26)
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == ')') {
            keycode = HID_KEY_0;  // '0' key (0x27)
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '-') {
            keycode = HID_KEY_MINUS;
        } else if (c == '_') {
            keycode = HID_KEY_MINUS;
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '=') {
            keycode = HID_KEY_EQUAL;
        } else if (c == '+') {
            keycode = HID_KEY_EQUAL;
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '[') {
            keycode = HID_KEY_LEFTBRACE;
        } else if (c == '{') {
            keycode = HID_KEY_LEFTBRACE;
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == ']') {
            keycode = HID_KEY_RIGHTBRACE;
        } else if (c == '}') {
            keycode = HID_KEY_RIGHTBRACE;
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '\\') {
            keycode = HID_KEY_BACKSLASH;
        } else if (c == '|') {
            keycode = HID_KEY_BACKSLASH;
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == ';') {
            keycode = HID_KEY_SEMICOLON;
        } else if (c == ':') {
            keycode = HID_KEY_SEMICOLON;
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '\'') {
            keycode = HID_KEY_APOSTROPHE;
        } else if (c == '"') {
            keycode = HID_KEY_APOSTROPHE;
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '`') {
            keycode = HID_KEY_GRAVE;
        } else if (c == '~') {
            keycode = HID_KEY_GRAVE;
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == ',') {
            keycode = HID_KEY_COMMA;
        } else if (c == '<') {
            keycode = HID_KEY_COMMA;
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '.') {
            keycode = HID_KEY_PERIOD;
        } else if (c == '>') {
            keycode = HID_KEY_PERIOD;
            mod = HID_MOD_LEFT_SHIFT;
        } else if (c == '/') {
            keycode = HID_KEY_SLASH;
        } else if (c == '?') {
            keycode = HID_KEY_SLASH;
            mod = HID_MOD_LEFT_SHIFT;
        } else if ((unsigned char)c == 0xC3 || (unsigned char)c == 0xD7) {
            /* UTF-8 multiplication sign × (0xC3 0x97) - type asterisk instead */
            keycode = HID_KEY_1 + 7;  // '8' key (Shift+8 = *)
            mod = HID_MOD_LEFT_SHIFT;
        }
        /* Unrecognized character: skip (keycode remains 0) */

        /* Send the keystroke if we found a valid keycode mapping */
        if (keycode) {
            send_key(keycode, mod);
        }
    }
}
