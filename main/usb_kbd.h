#pragma once
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t usb_kbd_init(void);

bool usb_kbd_is_connected(void);
bool usb_kbd_is_mounted(void);
bool usb_kbd_is_ready(void);

void usb_kbd_type_text(const char *s);
void usb_kbd_press_enter(void);

#ifdef __cplusplus
}
#endif