| Supported Targets | ESP32-S3 |
| ----------------- | -------- |

| Supported LCD Controller    | ST7701 |
| ----------------------------| -------|

| Supported Touch Controller  |  GT911 |
| ----------------------------| -------|

# Waveshare ESP32-S3 Keyboard

A configurable BLE HID keyboard built on ESP32-S3 with LVGL touchscreen UI.

## Features

* **5x4 grid layout** - 20 configurable buttons per page, 4 pages total (80 snippets)
* **BLE HID keyboard** - Connects wirelessly via Bluetooth to any device
* **SD card configuration** - Load custom text snippets and settings from SD card
* **Touch UI** - Built with LVGL on RGB LCD display with GT911 touch controller
* **Dual-core architecture** - CPU0 handles BLE/SD, CPU1 handles LVGL/touch
* **Visual feedback** - Connection indicator (green=connected, red=disconnected)
* **Secondary actions** - Double-tap or long-press support for alternate snippets per button
* **Inter font** - Includes Lithuanian character support

This project uses [esp_timer](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/system/esp_timer.html) for LVGL ticks and a dedicated task for `lv_timer_handler()` with proper mutex protection for thread safety.

## Hardware Required

* Waveshare ESP32-S3 development board with ESP32-S3R8
* Waveshare 7-inch RGB LCD panel (800x480) with GT911 touch controller
* MicroSD card (for configuration and snippets)
* USB cable for power supply and programming

## ESP-IDF Required

* ESP-IDF v5.2

### Hardware Connection

The connection between ESP Board and the LCD is as follows:

```
       ESP Board                           RGB  Panel
+-----------------------+              +-------------------+
|                   GND +--------------+GND                |
|                       |              |                   |
|                   3V3 +--------------+VCC                |
|                       |              |                   |
|                   PCLK+--------------+PCLK               |
|                       |              |                   |
|             DATA[15:0]+--------------+DATA[15:0]         |
|                       |              |                   |
|                  HSYNC+--------------+HSYNC              |
|                       |              |                   |
|                  VSYNC+--------------+VSYNC              |
|                       |              |                   |
|                     DE+--------------+DE                 |
|                       |              |                   |
|               BK_LIGHT+--------------+BLK                |
+-----------------------+              |                   |
                               3V3-----+DISP_EN            |
                                       |                   |
                                       +-------------------+
```

* The LCD and touch parameters are configured in [main.c](main/main.c) and related driver files
* Panel resolution mode is selected in [main/lvgl_port.h](main/lvgl_port.h) via `ESP_PANEL_USE_1024_600_LCD` (set to `0` for SKU 27078 / 7-inch 800x480)
* Button snippets and configuration are loaded from the SD card
* LVGL parameters can be adjusted through `menuconfig` or in the LVGL component configuration

### Configure the Project

Run `idf.py menuconfig` and navigate to `Example Configuration` menu.

### Build and Flash

Run `idf.py set-target esp32s3` to select the target chip.

Run `idf.py -p PORT build flash monitor` to build, flash and monitor the project. A fancy animation will show up on the LCD as expected.

The first time you run `idf.py` for the example will cost extra time as the build system needs to address the component dependencies and downloads the missing components from registry into `managed_components` folder.

(To exit the serial monitor, type ``Ctrl-]``.)

See the [Getting Started Guide](https://docs.espressif.com/projects/esp-idf/en/latest/get-started/index.html) for full steps to configure and use ESP-IDF to build projects.
