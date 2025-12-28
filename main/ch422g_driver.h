/**
 * @file ch422g_driver.h
 * @brief CH422G GPIO expander driver for Waveshare ESP32-S3 boards
 *
 * The CH422G chip on Waveshare boards controls GPIO routing for multiple peripherals:
 * - Touch panel (GT911) routing and reset
 * - SD card SPI routing
 *
 * Both peripherals share the same I2C pins (GPIO 8/9) through the CH422G multiplexer.
 * This driver provides initialization for both configurations.
 */

#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize CH422G for SD card routing
 *
 * This must be called BEFORE SPI/SD card initialization on cold boot.
 * Configures CH422G to route SPI signals to the SD card slot.
 *
 * Sequence:
 * 1. Initialize I2C (if not already done)
 * 2. Wait for CH422G power-up stabilization
 * 3. Write 0x01 to register 0x24
 * 4. Write 0x0A to register 0x38
 * 5. Wait for routing to settle
 *
 * @return ESP_OK on success, ESP_FAIL on I2C errors
 */
esp_err_t ch422g_init_sd_routing(void);

/**
 * @brief Initialize CH422G for touch panel (GT911) routing
 *
 * This must be called BEFORE GT911 touch initialization.
 * Configures CH422G to route I2C signals to GT911 and performs touch reset.
 *
 * Sequence:
 * 1. Initialize I2C (if not already done)
 * 2. Write 0x01 to register 0x24
 * 3. Write 0x2C to register 0x38
 * 4. Toggle GPIO4 for touch reset
 * 5. Write 0x2E to register 0x38
 *
 * @return ESP_OK on success, ESP_FAIL on I2C errors
 */
esp_err_t ch422g_init_touch_routing(void);

#ifdef __cplusplus
}
#endif
