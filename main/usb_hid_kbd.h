#pragma once
#include "esp_err.h"

esp_err_t usb_hid_kbd_init(void);
void usb_hid_kbd_send_text(const char *txt);