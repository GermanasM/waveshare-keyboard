#pragma once
#include <stdbool.h>
#include "esp_err.h"

bool kbd_is_connected(void);


esp_err_t kbd_init(void);
bool kbd_is_mounted(void);
esp_err_t kbd_type_text(const char *s);
