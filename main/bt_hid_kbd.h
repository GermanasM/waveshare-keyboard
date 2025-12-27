#pragma once
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize Bluetooth Low Energy (BLE) HID keyboard
 *
 * Sets up BLE stack and HID device service using ESP-IDF BLE APIs.
 * Configures extended advertising with legacy mode for compatibility.
 * Device will advertise as "ESP32 Keyboard" and be discoverable for pairing.
 *
 * Note: ESP32-S3 only supports BLE, not Classic Bluetooth.
 * Runs on CPU0 (I/O core) as configured in sdkconfig.defaults.
 *
 * @return ESP_OK on success, error code otherwise
 */
esp_err_t bt_hid_kbd_init(void);

/**
 * @brief Check if Bluetooth HID is connected to a host
 *
 * Use this before sending keystrokes to verify connection status.
 *
 * @return true if connected to host device (Mac, PC, phone, etc.)
 *         false if not connected or pairing in progress
 */
bool bt_hid_kbd_is_connected(void);

/**
 * @brief Type a text string via Bluetooth HID keyboard
 *
 * Sends keystrokes character by character over BLE HID.
 * Each keystroke includes press + release with 12ms delay between keys.
 * Only sends if currently connected to a host.
 *
 * Supports:
 * - Letters: a-z, A-Z
 * - Numbers: 0-9
 * - Special characters: !@#$%^&*()_+-=[]{}|\;:'",.<>/?
 * - Control keys (from SD config escape sequences):
 *   \x02 = Enter, \x03 = Tab, \x04 = Esc
 *   \x05 = Left Arrow, \x06 = Right Arrow
 *   \x07 = Up Arrow, \x08 = Down Arrow
 *   \x0A = Backspace, \x0B = Delete
 *
 * @param s Null-terminated string to type (may contain escape sequences)
 */
void bt_hid_kbd_type_text(const char *s);

/**
 * @brief Send ENTER key press via Bluetooth HID
 *
 * Convenience function to send a single Enter keystroke.
 * Only sends if connected to host.
 */
void bt_hid_kbd_press_enter(void);

#ifdef __cplusplus
}
#endif
