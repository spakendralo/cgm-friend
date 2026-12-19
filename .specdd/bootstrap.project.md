# SpecDD project specific overrides

Project facts and rules for dexcom-friend. They apply to every spec in this project.

## Hardware
- **Board:** Waveshare ESP32-S3-Touch-AMOLED-1.8, **version 2** (the version is on the label on the back).
  - V2 uses different chips than V1. Never use V1 code (SH8601 / FT3168) for this board.
- **MCU:** ESP32-S3 with 16 MB flash and 8 MB octal (OPI) PSRAM.
- **Display:** 1.8" AMOLED, 368 × 448, **CO5300** controller, QSPI bus.
- **Touch:** **CST820** on I2C. In Waveshare's code it goes through the `Arduino_CST816x` class.
- **IO expander:** XCA9554 / TCA9554 at I2C address `0x20`. Waveshare's V2 examples set pins 0–2 LOW, wait 20 ms, then set them HIGH at startup. What each of those pins controls isn't documented.

### Pins (from Waveshare's V2 `pin_config.h`)
| Function | GPIO |
|---|---|
| LCD_CS | 12 |
| LCD_SCLK | 11 |
| LCD_SDIO0–3 | 4, 5, 6, 7 |
| LCD reset | none (`GFX_NOT_DEFINED`) |
| I2C SDA | 15 |
| I2C SCL | 14 |
| Touch INT | 21 |

PlatformIO builds this project as a generic `esp32-s3-devkitc-1`, so the board's own pin names aren't available. Always define the pins yourself, and pass them explicitly: `Wire.begin(15, 14)`.

### Display setup that works (confirmed on the board)
```cpp
#include <Arduino_GFX_Library.h>
Arduino_DataBus *bus = new Arduino_ESP32QSPI(12, 11, 4, 5, 6, 7);
Arduino_CO5300 *gfx = new Arduino_CO5300(bus, GFX_NOT_DEFINED, 0, 368, 448, 16, 0, 0, 0);
```
The trailing `16, 0, 0, 0` are column/row offsets and are required.

## Toolchain
- **IDE:** CLion with the PlatformIO plugin. PlatformIO Core is installed with Homebrew.
- **Platform:** pioarduino (community fork of platform-espressif32), for Arduino-ESP32 core 3.x. The standard `espressif32` platform is too old.
- **Framework:** Arduino. Code lives in `src/main.cpp`, not `.ino` files.
- **All settings live in `platformio.ini`:**
  - flash size 16 MB, `default_16MB.csv` partitions
  - `memory_type = qio_opi` for the OPI PSRAM
  - `-DARDUINO_USB_CDC_ON_BOOT=1`
  - `monitor_speed = 115200`
- **Libraries** go in `lib_deps` in `platformio.ini`, always pinned to a version:
  - `moononournation/GFX Library for Arduino@1.7.0`
- Build/upload from the command line: `pio run`, `pio run -t upload`, `pio device monitor`.
- Reference examples: https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.8, under `examples/arduino-v2/`.

## Project rules
- Run `pio run` before reporting code as done. If it has not been run on the board, say so.
- When adding a library, give its exact name and pinned version in `lib_deps`, and list it under Toolchain above.
