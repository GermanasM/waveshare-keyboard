/**
 * @file ch422g_driver.c
 * @brief CH422G GPIO expander driver implementation
 *
 * Provides unified CH422G initialization for both SD card and touch panel routing.
 */

#include "ch422g_driver.h"
#include "esp_log.h"
#include "esp_system.h"
#include "driver/i2c.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_rom_sys.h"

static const char *TAG = "CH422G";

/* I2C configuration (shared with touch panel) */
#define I2C_MASTER_SCL_IO           9
#define I2C_MASTER_SDA_IO           8
#define I2C_MASTER_NUM              0
#define I2C_MASTER_FREQ_HZ          400000
#define I2C_MASTER_TIMEOUT_MS       1000

/* CH422G register addresses (these are internal registers, not I2C device addresses) */
#define CH422G_REG_CTRL1            0x24
#define CH422G_REG_CTRL2            0x38

/* GPIO pin used for touch reset sequence */
#define GPIO_TOUCH_RESET_PIN        4
#define GPIO_TOUCH_RESET_PIN_SEL    (1ULL << GPIO_TOUCH_RESET_PIN)

/* Static flag to prevent multiple I2C initializations */
static bool i2c_initialized = false;

/**
 * @brief Initialize I2C master (idempotent)
 *
 * This function can be called multiple times safely.
 * Only initializes I2C on first call.
 *
 * @return ESP_OK on success
 */
static esp_err_t i2c_master_init(void)
{
    /* Skip if already initialized */
    if (i2c_initialized) {
        ESP_LOGD(TAG, "I2C already initialized, skipping");
        return ESP_OK;
    }

    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = I2C_MASTER_SDA_IO,
        .scl_io_num = I2C_MASTER_SCL_IO,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = I2C_MASTER_FREQ_HZ,
    };

    esp_err_t ret = i2c_param_config(I2C_MASTER_NUM, &conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "I2C param config failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = i2c_driver_install(I2C_MASTER_NUM, conf.mode, 0, 0, 0);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "I2C driver install failed: %s", esp_err_to_name(ret));
        return ret;
    }

    i2c_initialized = true;
    ESP_LOGI(TAG, "I2C initialized (SCL=%d, SDA=%d, freq=%d Hz)",
             I2C_MASTER_SCL_IO, I2C_MASTER_SDA_IO, I2C_MASTER_FREQ_HZ);
    return ESP_OK;
}

esp_err_t ch422g_init_sd_routing(void)
{
    /* Check reset reason - only initialize on power-on reset */
    esp_reset_reason_t reset_reason = esp_reset_reason();

    if (reset_reason != ESP_RST_POWERON) {
        ESP_LOGW(TAG, "Skipping CH422G SD routing init (reset reason: %d, not power-on)", reset_reason);
        ESP_LOGW(TAG, "SD card will not be available after soft reset");
        return ESP_OK;  // Return success to continue boot
    }

    ESP_LOGI(TAG, "Initializing CH422G for SD card routing (power-on reset detected)");

    /* Step 1: Initialize I2C */
    esp_err_t ret = i2c_master_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize I2C for CH422G");
        return ret;
    }

    /* Step 2: Wait for CH422G stabilization
     * On cold boot: allows power-up settling (50-150ms recommended)
     */
    vTaskDelay(pdMS_TO_TICKS(150));
    ESP_LOGD(TAG, "CH422G stabilization delay complete");

    /* Step 3: Reset CH422G to known state (write 0x00 to both registers) */
    uint8_t buf = 0x00;
    i2c_master_write_to_device(I2C_MASTER_NUM, CH422G_REG_CTRL1, &buf, 1,
                               I2C_MASTER_TIMEOUT_MS / portTICK_PERIOD_MS);
    i2c_master_write_to_device(I2C_MASTER_NUM, CH422G_REG_CTRL2, &buf, 1,
                               I2C_MASTER_TIMEOUT_MS / portTICK_PERIOD_MS);
    vTaskDelay(pdMS_TO_TICKS(50));  // Allow reset to take effect
    ESP_LOGD(TAG, "CH422G reset to default state");

    /* Step 4: Write 0x01 to register 0x24 */
    buf = 0x01;
    ret = i2c_master_write_to_device(I2C_MASTER_NUM, CH422G_REG_CTRL1, &buf, 1,
                                     I2C_MASTER_TIMEOUT_MS / portTICK_PERIOD_MS);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to write 0x01 to CH422G reg 0x24: %s", esp_err_to_name(ret));
        return ret;
    }
    ESP_LOGD(TAG, "Wrote 0x01 to CH422G register 0x24");

    /* Step 5: Write 0x0A to register 0x38 (enable SD card routing) */
    buf = 0x0A;
    ret = i2c_master_write_to_device(I2C_MASTER_NUM, CH422G_REG_CTRL2, &buf, 1,
                                     I2C_MASTER_TIMEOUT_MS / portTICK_PERIOD_MS);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to write 0x0A to CH422G reg 0x38: %s", esp_err_to_name(ret));
        return ret;
    }
    ESP_LOGD(TAG, "Wrote 0x0A to CH422G register 0x38 (SD routing enabled)");

    /* Step 6: Wait for routing to settle */
    vTaskDelay(pdMS_TO_TICKS(10));

    ESP_LOGI(TAG, "CH422G SD card routing initialized successfully");
    return ESP_OK;
}

esp_err_t ch422g_init_touch_routing(void)
{
    ESP_LOGI(TAG, "Initializing CH422G for touch panel routing");

    /* Step 1: Initialize I2C */
    esp_err_t ret = i2c_master_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize I2C for CH422G");
        return ret;
    }

    /* Step 2: Initialize GPIO4 for touch reset sequence */
    gpio_config_t io_conf = {
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = GPIO_TOUCH_RESET_PIN_SEL,
        .pull_down_en = 0,
        .pull_up_en = 0,
    };
    ret = gpio_config(&io_conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to configure GPIO%d for touch reset", GPIO_TOUCH_RESET_PIN);
        return ret;
    }

    /* Step 3: CH422G touch routing sequence */
    uint8_t buf;

    /* Write 0x01 to register 0x24 */
    buf = 0x01;
    ret = i2c_master_write_to_device(I2C_MASTER_NUM, CH422G_REG_CTRL1, &buf, 1,
                                     I2C_MASTER_TIMEOUT_MS / portTICK_PERIOD_MS);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to write 0x01 to CH422G reg 0x24: %s", esp_err_to_name(ret));
        return ret;
    }

    /* Write 0x2C to register 0x38 (prepare for touch reset) */
    buf = 0x2C;
    ret = i2c_master_write_to_device(I2C_MASTER_NUM, CH422G_REG_CTRL2, &buf, 1,
                                     I2C_MASTER_TIMEOUT_MS / portTICK_PERIOD_MS);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to write 0x2C to CH422G reg 0x38: %s", esp_err_to_name(ret));
        return ret;
    }

    /* Step 4: Toggle GPIO4 for GT911 touch reset */
    esp_rom_delay_us(100000);  // 100ms delay
    gpio_set_level(GPIO_TOUCH_RESET_PIN, 0);
    esp_rom_delay_us(100000);  // 100ms low pulse

    /* Write 0x2E to register 0x38 (complete touch reset) */
    buf = 0x2E;
    ret = i2c_master_write_to_device(I2C_MASTER_NUM, CH422G_REG_CTRL2, &buf, 1,
                                     I2C_MASTER_TIMEOUT_MS / portTICK_PERIOD_MS);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to write 0x2E to CH422G reg 0x38: %s", esp_err_to_name(ret));
        return ret;
    }

    /* Wait for touch controller to stabilize */
    esp_rom_delay_us(200000);  // 200ms delay

    ESP_LOGI(TAG, "CH422G touch panel routing initialized successfully");
    return ESP_OK;
}
