#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "esp_log.h"
#include "esp_err.h"

#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tusb.h"
#include "class/hid/hid_device.h"

#include "hid/kbd.h"

static const char *TAG = "kbd";

static bool s_inited = false;

// ------------------------- Queue / worker -------------------------

#define KBD_QUEUE_LEN            8
#define KBD_TEXT_MAX             96
#define HID_READY_POLL_MS        5
#define HID_READY_TIMEOUT_MS     1200
#define TYPE_INTERKEY_MS         8

typedef struct {
    char text[KBD_TEXT_MAX];
} kbd_job_t;

static QueueHandle_t s_kbd_q = NULL;
static TaskHandle_t  s_kbd_task = NULL;

static bool wait_hid_ready(uint32_t timeout_ms)
{
    TickType_t t0 = xTaskGetTickCount();
    TickType_t timeout_ticks = pdMS_TO_TICKS(timeout_ms);

    while ((xTaskGetTickCount() - t0) < timeout_ticks) {
        if (tud_mounted() && tud_hid_ready()) return true;
        vTaskDelay(pdMS_TO_TICKS(HID_READY_POLL_MS));
    }
    return false;
}

// -------------------- TinyUSB state helpers -----------------------

bool kbd_is_connected(void)
{
    // Physical presence of host (VBUS/session); can be true even before enumeration.
    return tud_connected();
}

bool kbd_is_mounted(void)
{
    return tud_mounted();
}

// NOTE:
// Do NOT define tud_mount_cb / tud_umount_cb / tud_suspend_cb / tud_resume_cb here.
// In your project, managed component espressif__esp_tinyusb already defines them,
// and redefining them causes a linker error.

// esp_tinyusb event callback (still useful)
static void tusb_event_cb(tinyusb_event_t *event, void *arg)
{
    (void)arg;
    if (!event) return;

    switch (event->id) {
        case TINYUSB_EVENT_ATTACHED:
            ESP_LOGI(TAG, "USB ATTACHED (host detected)");
            break;
        case TINYUSB_EVENT_DETACHED:
            ESP_LOGI(TAG, "USB DETACHED");
            break;
        default:
            ESP_LOGI(TAG, "USB event id=%d", (int)event->id);
            break;
    }
}

// ---------------- HID report descriptor + callbacks ----------------

// Keep exactly ONE definition of these callbacks in the entire project.
static const uint8_t hid_report_desc[] = { TUD_HID_REPORT_DESC_KEYBOARD() };

uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{
    (void)instance;
    return hid_report_desc;
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id,
                               hid_report_type_t report_type,
                               uint8_t *buffer, uint16_t reqlen)
{
    (void)instance; (void)report_id; (void)report_type;
    (void)buffer; (void)reqlen;
    return 0;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id,
                           hid_report_type_t report_type,
                           uint8_t const *buffer, uint16_t bufsize)
{
    (void)instance; (void)report_id; (void)report_type;
    (void)buffer; (void)bufsize;
}

// ---------------- Descriptors for esp_tinyusb ----------------

enum { ITF_NUM_HID = 0, ITF_NUM_TOTAL };
#define EPNUM_HID        0x81
#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN)

static const tusb_desc_device_t desc_device = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200,
    .bDeviceClass       = 0x00,
    .bDeviceSubClass    = 0x00,
    .bDeviceProtocol    = 0x00,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = 0xCafe,
    .idProduct          = 0x4011,
    .bcdDevice          = 0x0100,
    .iManufacturer      = 0x01,
    .iProduct           = 0x02,
    .iSerialNumber      = 0x03,
    .bNumConfigurations = 0x01
};

static const uint8_t desc_fs_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN,
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),

    TUD_HID_DESCRIPTOR(ITF_NUM_HID, 0, HID_ITF_PROTOCOL_KEYBOARD,
                       sizeof(hid_report_desc), EPNUM_HID, 16, 5),
};

static const char *string_desc_arr[] = {
    (const char[]){ 0x09, 0x04 },  // English (0x0409)
    "GermanasLab",
    "ESP32-S3 LVGL Macro Keyboard",
    "0001",
};

static const tinyusb_desc_config_t desc_cfg = {
    .device            = &desc_device,
    .qualifier         = NULL,
    .string            = string_desc_arr,
    .string_count      = 4,
    .full_speed_config = desc_fs_configuration,
    .high_speed_config = NULL
};

// ---------------- Minimal ASCII->HID and typing ----------------

static bool ascii_to_hid(char c, uint8_t *keycode, bool *shift)
{
    *shift = false;

    if (c >= 'a' && c <= 'z') { *keycode = HID_KEY_A + (c - 'a'); return true; }
    if (c >= 'A' && c <= 'Z') { *keycode = HID_KEY_A + (c - 'A'); *shift = true; return true; }
    if (c >= '1' && c <= '9') { *keycode = HID_KEY_1 + (c - '1'); return true; }
    if (c == '0')            { *keycode = HID_KEY_0; return true; }

    switch (c) {
        case ' ':  *keycode = HID_KEY_SPACE; return true;
        case '\n': *keycode = HID_KEY_ENTER; return true;
        case '.':  *keycode = HID_KEY_PERIOD; return true;
        case '-':  *keycode = HID_KEY_MINUS; return true;
        default:   return false;
    }
}

static void send_key(uint8_t keycode, bool shift)
{
    const uint8_t mod = shift ? KEYBOARD_MODIFIER_LEFTSHIFT : 0;
    uint8_t kc[6] = { keycode, 0, 0, 0, 0, 0 };

    // Press
    tud_hid_keyboard_report(0, mod, kc);
    vTaskDelay(pdMS_TO_TICKS(TYPE_INTERKEY_MS));

    // Release
    tud_hid_keyboard_report(0, 0, NULL);
    vTaskDelay(pdMS_TO_TICKS(TYPE_INTERKEY_MS));
}

// Internal: does real typing, assumes called from worker task
static esp_err_t kbd_type_text_impl(const char *s)
{
    if (!s || !s[0]) return ESP_OK;

    // Strong gating: mounted + endpoint ready
    if (!wait_hid_ready(HID_READY_TIMEOUT_MS)) {
        ESP_LOGW(TAG, "HID not ready (connected=%d mounted=%d ready=%d)",
                 (int)tud_connected(), (int)tud_mounted(), (int)tud_hid_ready());
        return ESP_ERR_INVALID_STATE;
    }

    for (size_t i = 0; s[i]; i++) {
        uint8_t keycode = 0;
        bool shift = false;
        if (ascii_to_hid(s[i], &keycode, &shift)) {
            send_key(keycode, shift);
        } else {
            ESP_LOGW(TAG, "Unsupported char 0x%02X '%c'", (unsigned char)s[i], s[i]);
        }
    }
    return ESP_OK;
}

// Worker task: receives queued text and types it safely
static void kbd_worker_task(void *arg)
{
    (void)arg;
    kbd_job_t job;

    ESP_LOGI(TAG, "kbd worker started");

    while (1) {
        if (xQueueReceive(s_kbd_q, &job, portMAX_DELAY) == pdTRUE) {
            esp_err_t err = kbd_type_text_impl(job.text);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "kbd_type_text failed: %s", esp_err_to_name(err));
            }
        }
    }
}

// Public API: queue text from UI safely
esp_err_t kbd_queue_text(const char *s)
{
    if (!s_inited || !s_kbd_q) return ESP_ERR_INVALID_STATE;

    kbd_job_t job = {0};
    if (s) strlcpy(job.text, s, sizeof(job.text));

    if (xQueueSend(s_kbd_q, &job, 0) != pdTRUE) {
        ESP_LOGW(TAG, "kbd queue full, dropping");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

// Backwards-compatible: keep your old function name,
// but make it queue-based so existing UI calls stop touching USB directly.
esp_err_t kbd_type_text(const char *s)
{
    return kbd_queue_text(s);
}

// ---------------- Init ----------------

esp_err_t kbd_init(void)
{
    if (s_inited) return ESP_OK;

    // Use the same approach as the working simple keyboard project
    const tinyusb_config_t cfg = {
        .device_descriptor = &desc_device,
        .string_descriptor = (const char **)string_desc_arr,
        .string_descriptor_count = 4,
        .external_phy = false,
        .configuration_descriptor = desc_fs_configuration,
    };

    esp_err_t err = tinyusb_driver_install(&cfg);
    ESP_LOGI(TAG, "tinyusb_driver_install -> %s", esp_err_to_name(err));
    if (err != ESP_OK) return err;

    // Create queue + worker task
    s_kbd_q = xQueueCreate(KBD_QUEUE_LEN, sizeof(kbd_job_t));
    if (!s_kbd_q) {
        ESP_LOGE(TAG, "xQueueCreate failed");
        return ESP_ERR_NO_MEM;
    }

    BaseType_t ok = xTaskCreatePinnedToCore(
        kbd_worker_task, "kbd_worker", 4096, NULL, 6, &s_kbd_task, 0
    );
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "xTaskCreatePinnedToCore failed");
        return ESP_ERR_NO_MEM;
    }

    s_inited = true;
    return ESP_OK;
}

