#include <string.h>

#include "esp_log.h"
#include "esp_check.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "tinyusb.h"
#include "tinyusb_default_config.h"   // TINYUSB_DEFAULT_CONFIG()
#include "tusb.h"
#include "class/hid/hid_device.h"

#include "usb_kbd.h"

static const char *TAG = "usb_kbd";

#define REPORT_ID_KBD  1
#define ITF_NUM_HID    0
#define STR_IDX_HID    4

#define TUSB_DESC_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN)

/* ---- HID report descriptor (keyboard) ---- */
static const uint8_t hid_report_descriptor[] = {
    TUD_HID_REPORT_DESC_KEYBOARD(HID_REPORT_ID(REPORT_ID_KBD))
};

/* ---- String descriptors ---- */
static const char *hid_string_descriptor[] = {
    (char[]){0x09, 0x04},            // 0: English (0x0409)
    "Espressif",                      // 1: Manufacturer
    "ESP32-S3 LVGL Keyboard",         // 2: Product
    "123456",                         // 3: Serial
    "HID Keyboard",                   // 4: Interface
};

/* ---- Full-speed configuration descriptor (REQUIRED by esp_tinyusb) ---- */
static const uint8_t hid_configuration_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, TUSB_DESC_TOTAL_LEN,
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),

    /* boot=true helps some hosts recognize it as “real keyboard” */
    TUD_HID_DESCRIPTOR(ITF_NUM_HID, STR_IDX_HID, true,
                       sizeof(hid_report_descriptor),
                       0x81, 16, 10),
};

/* ---- TinyUSB HID callbacks ---- */
uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{
    (void)instance;
    return hid_report_descriptor;
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id,
                               hid_report_type_t report_type,
                               uint8_t *buffer, uint16_t reqlen)
{
    (void)instance; (void)report_id; (void)report_type; (void)buffer; (void)reqlen;
    return 0;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id,
                           hid_report_type_t report_type,
                           uint8_t const *buffer, uint16_t bufsize)
{
    (void)instance; (void)report_id; (void)report_type; (void)buffer; (void)bufsize;
}

/* ---- TinyUSB event handler for connection debugging ---- */
static void tinyusb_event_handler(const tinyusb_event_t *event, void *arg)
{
    (void)arg;

    switch (event->id) {
    case TINYUSB_EVENT_ATTACHED:
        ESP_LOGI(TAG, "*** USB DEVICE MOUNTED ***");
        break;
    case TINYUSB_EVENT_DETACHED:
        ESP_LOGW(TAG, "*** USB DEVICE UNMOUNTED ***");
        break;
    default:
        break;
    }
}

/* ---- Public API ---- */
esp_err_t usb_kbd_init(void)
{
    ESP_LOGI(TAG, "Init TinyUSB HID");

    tinyusb_config_t cfg = TINYUSB_DEFAULT_CONFIG();

    /* Task settings are configured in sdkconfig.defaults:
     * - Stack: 4096 bytes
     * - Priority: 7 (high for USB stability)
     * - CPU: 0 (I/O core, paired with kbd_worker)
     * Do not override here to avoid conflicts with sdkconfig */

    /* Register event handler for connection debugging */
    cfg.event_cb = tinyusb_event_handler;
    cfg.event_arg = NULL;

    /* Descriptors */
    cfg.descriptor.device = NULL; /* use default device descriptor */
    cfg.descriptor.qualifier = NULL;
    cfg.descriptor.string = hid_string_descriptor;
    cfg.descriptor.string_count = sizeof(hid_string_descriptor) / sizeof(hid_string_descriptor[0]);
    cfg.descriptor.full_speed_config = hid_configuration_descriptor;
    cfg.descriptor.high_speed_config = NULL; /* ESP32-S3 is FS */

    esp_err_t err = tinyusb_driver_install(&cfg);
    ESP_RETURN_ON_ERROR(err, TAG, "tinyusb_driver_install failed");

    ESP_LOGI(TAG, "TinyUSB HID installed");
    return ESP_OK;
}

bool usb_kbd_is_connected(void)
{
    return tud_connected();
}

bool usb_kbd_is_mounted(void)
{
    return tud_mounted();
}

bool usb_kbd_is_ready(void)
{
    return tud_hid_ready();
}

/* ---- sending keys ---- */
static void send_key(uint8_t keycode, uint8_t modifier)
{
    uint8_t keys[6] = { keycode, 0, 0, 0, 0, 0 };

    tud_hid_keyboard_report(REPORT_ID_KBD, modifier, keys);
    vTaskDelay(pdMS_TO_TICKS(12));

    tud_hid_keyboard_report(REPORT_ID_KBD, 0, NULL);
    vTaskDelay(pdMS_TO_TICKS(12));
}

void usb_kbd_press_enter(void)
{
    if (!tud_mounted()) return;
    send_key(HID_KEY_ENTER, 0);
}

void usb_kbd_type_text(const char *s)
{
    if (!tud_mounted() || !tud_hid_ready() || !s) return;

    while (*s) {
        char c = *s++;
        uint8_t keycode = 0;
        uint8_t mod = 0;

        if (c >= 'a' && c <= 'z') keycode = HID_KEY_A + (c - 'a');
        else if (c >= 'A' && c <= 'Z') { keycode = HID_KEY_A + (c - 'A'); mod = KEYBOARD_MODIFIER_LEFTSHIFT; }
        else if (c >= '0' && c <= '9') keycode = HID_KEY_0 + (c - '0');
        else if (c == ' ') keycode = HID_KEY_SPACE;
        else if (c == '!') { keycode = HID_KEY_1; mod = KEYBOARD_MODIFIER_LEFTSHIFT; }
        else if (c == '.') keycode = HID_KEY_PERIOD;
        else if (c == ',') keycode = HID_KEY_COMMA;
        else if (c == '-') keycode = HID_KEY_MINUS;
        else if (c == '\n') keycode = HID_KEY_ENTER;

        if (keycode) send_key(keycode, mod);
    }
}