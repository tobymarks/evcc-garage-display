# Porting to another board

This guide is for developers building their own firmware. The project’s browser installer, published firmware and update feed are for the Guition ESP32-4848S040C only. A community port is a separate build from your fork, not an option in the official installer. If you have the Guition board and just want to set it up, use the [quick start](https://tobymarks.github.io/evcc-garage-display/quickstart.html).

## Start from the Guition build

Use `pio run -e panel` as the reference build. In your fork, create a separate PlatformIO environment for the port. Leave the `panel` default and the settings it inherits from `[env]` unchanged; set hardware-specific overrides on your new environment.

| Where to look | What to check on your board |
| --- | --- |
| [`platformio.ini`](../platformio.ini) | The Guition build uses pioarduino (Arduino on ESP-IDF), the `esp32-s3-devkitc-1` board definition, `qio_opi` memory, QIO flash and 16 MB of flash. Check your chip, flash, PSRAM, upload method and framework support. The `custom_sdkconfig` options include RGB/PSRAM settings for this build; don’t assume they apply to another chip or panel interface. |
| [`partitions.csv`](../partitions.csv) | The reference layout has two OTA app slots and assumes 16 MB of flash. Use a layout that fits your board and build; verify slot sizes and offsets before uploading. |
| [`src/board.h`](../src/board.h) | Check resolution, pixel clock and sync timings, RGB pin mapping and order, panel-init SPI pins, backlight pin and PWM, and touch I²C pins against the board documentation. Keep your pin definitions separate from the Guition ones. |
| [`src/display.cpp`](../src/display.cpp) | The code initializes the ST7701S over 3-wire SPI, drives the panel through `esp_lcd` RGB with a PSRAM framebuffer and bounce buffers, and reads GT911 touch over I²C. Changing pins is not enough for a different controller or interface. Check touch coordinates, rotation and backlight polarity against the actual hardware. |
| [`src/ui.cpp`](../src/ui.cpp) | The layout uses fixed 480 × 480 coordinates in several places. Changing `LCD_WIDTH` and `LCD_HEIGHT` alone won’t resize the UI. |

## Keep updates separate

The updater in [`src/updater.cpp`](../src/updater.cpp) reads the project feed defined in [`src/config.h`](../src/config.h). Don’t let a port use that feed: turning off automatic updates in the settings stops automatic installation but does not stop checks or a manual install. Disable the project updater for your target or configure a separate feed for that exact board. Make the setup and settings controls match the update methods your build actually supports. Leave the [Pages workflow](../.github/workflows/pages.yml) and the official installer unchanged.

## Check the port on hardware

Build the new environment explicitly and upload over USB using that environment, not the browser installer or `panel_ota`. Have a way to recover over USB before trying any network update. Check that the display boots repeatedly, looks stable under Wi-Fi load, dims and wakes correctly, and that taps, swipes and rotation match the displayed positions. With a test evcc instance, check that changing modes and holding to stop affect only the selected charging point. Also rebuild `panel`: a successful Guition CI build does not test the port or its hardware.

If you share a port, include the exact board and revision, the environment name, the build and upload steps, the supported update method and what you tested on the device.
