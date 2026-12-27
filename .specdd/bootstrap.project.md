# SpecDD project specific overrides

Project facts and rules for dexcom-friend. They apply to every spec in this project.

## Hardware
- **Board:** Waveshare ESP32-S3-Touch-AMOLED-1.8, **version 2** (the version is on the label on the back).
  - V2 uses different chips than V1. Never use V1 code (SH8601 / FT3168) for this board.
- **MCU:** ESP32-S3 with 16 MB flash and 8 MB octal (OPI) PSRAM.
- **Display:** 1.8" AMOLED, 368 × 448, **CO5300** controller, QSPI bus.
- **Touch:** **CST820** on I2C. In Waveshare's code it goes through the `Arduino_CST816x` class.
- **IO expander:** XCA9554 / TCA9554 at I2C address `0x20`. Waveshare's V2 examples set pins 0–2 LOW, wait 20 ms, then set them HIGH at startup. What each of those pins controls isn't documented.
  - **Run this sequence before `gfx->begin()`** (confirmed on the board 2026-12-25). Pulsing pins 0–2 LOW after the display has started blanks the screen: drawing calls still succeed, but nothing shows.
  - The expander keeps its register values across an ESP32 reset. After a reset it read config `0x78` (pins 0–2 and 7 outputs) and output `0xFF`.

### Pins (from Waveshare's `examples/arduino/libraries/board_config/pin_config.h`)
| Function | GPIO |
|---|---|
| LCD_CS | 12 |
| LCD_SCLK | 11 |
| LCD_SDIO0–3 | 4, 5, 6, 7 |
| LCD reset | none (`GFX_NOT_DEFINED`) |
| I2C SDA | 15 |
| I2C SCL | 14 |
| Touch INT | 21 |
| SD_MMC CLK | 2 |
| SD_MMC CMD | 1 |
| SD_MMC D0 | 3 |

### microSD (from Waveshare's `V2_14_LVGL_SD_Test`; mounting confirmed on the board 2026-12-25)
- The card uses the SD_MMC peripheral in **1-bit mode**, not SPI: `SD_MMC.setPins(2, 1, 3)`, then `SD_MMC.begin("/sdcard", true)`.
- Before mounting, the example sets IO expander pin 7 HIGH and waits 3 s. What pin 7 controls isn't documented. Do the same.
- Waveshare's `pin_config.h` says its shared pins were verified against the V1 board. The V2 SD example uses the same pins.
- Confirmed with a 32 GB SDHC card, mounted with the pin 7 HIGH step and the 3 s wait. Mounting without the wait has not been tried.

PlatformIO builds this project as a generic `esp32-s3-devkitc-1`, so the board's own pin names aren't available. Always define the pins yourself, and pass them explicitly: `Wire.begin(15, 14)`.

### Display setup that works (confirmed on the board)
```cpp
#include <Arduino_GFX_Library.h>
Arduino_DataBus *bus = new Arduino_ESP32QSPI(12, 11, 4, 5, 6, 7);
Arduino_CO5300 *gfx = new Arduino_CO5300(bus, GFX_NOT_DEFINED, 0, 368, 448, 16, 0, 0, 0);
```
The trailing `16, 0, 0, 0` are column/row offsets and are required.

### Brightness (confirmed on the board 2026-12-25)
- `gfx->setBrightness(level)` sets 255, 128 and 32 visibly. `setBrightness(0)` turns the panel dark.
- After `setBrightness(0)`, `setBrightness(255)` brings the picture back without calling `gfx->begin()` again.

### Touch setup that works (confirmed on the board 2026-12-25)
```cpp
#include <TouchDrvCST.hpp>
TouchDrvCSTXXX touch;
Wire.begin(15, 14);
touch.setPins(-1, -1);                     // no reset pin; INT is handled outside the driver
touch.setTouchDrvModel(TouchDrv_CST8XX);   // skip auto-detection, which probes the CST226 first and logs errors
touch.begin(Wire, CST816_SLAVE_ADDRESS);   // 0x15; do not pass the pins again once Wire is running
touch.disableAutoSleep();
```
- The chip reports model `CST820`, chip ID `0xB7`.
- Read taps by polling `touch.getTouchPoints()` over I2C. Don't use `touch.isPressed()` with the INT pin: it reads the pin level, but the CST820 only pulses it.
- Touch INT on GPIO 21 works: it gives several FALLING pulses (about 5–30) for every tap.
- Touch keeps working while the brightness is 0.
- Touch coordinates from the driver need no swap or mirror, but they do need a correction (measured 2026-12-27 with 30 taps on targets by one person, 15 in each rotation). Touches are reported too far from the middle of the screen, and a bit too low and to the right: up to 40–60 px too low near the bottom.
  - In the picture as the viewer sees it, so after turning for an upside-down picture: aimed x = 25.9 + 0.808 × reported x, aimed y = 17.1 + 0.844 × reported y. The same values fit both rotations.
  - The typical error drops from 28 to 12 px in x and from 34 to 14 px in y. `display::aimedPoint` applies it.
- **Two fingers can be detected, but not through SensorLib** (tested 2026-12-26). The point count in register `0x02` stays `1`, and `getTouchPoints()` returns one point.
  - Registers `0x09`–`0x0C` hold the second finger's coordinates (`0x09`/`0x0A` x, `0x0B`/`0x0C` y, high nibbles are flags). Without a second finger all four read `0xFF`. This is undocumented.
  - Read them with a separate I2C read of address `0x15` while a touch is active.
  - The second finger shows up to about 20 ms after the first, and drops out now and then while held. Treat one sighting during a touch as a two-finger touch.
  - Seen in 7 of 7 two-finger touches and in none of 3 one-finger taps.
- One tap is read as one tap when a press is detected as a change from no touch points to at least one. No debounce is needed.

### Motion sensor (confirmed on the board 2026-12-26)
- **QMI8658** on the shared I2C bus at address `0x6B` (`QMI8658_L_SLAVE_ADDRESS`), chip ID `0x05`.
- SensorLib@0.5.2 drives it through `sensor/imu/qmi8658/SensorQMI8658.hpp`. The top-level `SensorQMI8658.hpp` is deprecated; don't use it.
```cpp
#include <sensor/imu/qmi8658/SensorQMI8658.hpp>
SensorQMI8658 imu;
imu.begin(Wire, QMI8658_L_SLAVE_ADDRESS);           // Wire already runs on SDA 15 / SCL 14
imu.configAccel(AccelFullScaleRange::FS_2G, 31.25f);
imu.enableAccel();
// imu.readAccel(data): data.mps2.x/y/z in m/s²
```
- Axes, relative to the picture as drawn at rotation 0:
  - Upright, standing on the short bottom edge of the screen: x ≈ +1 g.
  - Upside down, on the other short edge: x ≈ −1 g.
  - Flat on its back, screen up: z ≈ −1 g.
  - So x runs along the long side of the screen (the picture's vertical axis), positive when upright, and y along the short side.

### Hardware check sketch
`src/hwcheck/hwcheck.cpp` checks the display, IO expander, microSD, touch, brightness and the motion sensor: `pio run -e hwcheck -t upload`.

## Toolchain
- **IDE:** CLion with the PlatformIO plugin. PlatformIO Core is installed with Homebrew.
- **Platform:** pioarduino (community fork of platform-espressif32), for Arduino-ESP32 core 3.x, pinned to release `55.03.313` (core 3.3.13). The standard `espressif32` platform is too old.
- **Framework:** Arduino. Code lives in `src/main.cpp`, not `.ino` files.
- **All settings live in `platformio.ini`:**
  - flash size 16 MB, `default_16MB.csv` partitions
  - `memory_type = qio_opi` for the OPI PSRAM
  - `-DARDUINO_USB_CDC_ON_BOOT=1`
  - `monitor_speed = 115200`
- **Libraries** go in `lib_deps` in `platformio.ini`, always pinned to a version:
  - `moononournation/GFX Library for Arduino@1.7.0`
  - `lewisxhe/SensorLib@0.5.2`: CST820 touch, through `TouchDrvCST.hpp`
  - `bblanchon/ArduinoJson@7.4.3`: Dexcom Share requests and responses
  - `olikraus/U8g2@2.36.18`: only its font data, drawn through Arduino_GFX's U8g2 font support
- Build/upload from the command line: `pio run`, `pio run -t upload`, `pio device monitor`.
- Reference examples: https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.8, V2 sketches are in `examples/arduino/examples/V2_*` (moved from `examples/arduino-v2/`).

## Project rules
- Run `pio run` before reporting code as done. If it has not been run on the board, say so.
- When adding a library, give its exact name and pinned version in `lib_deps`, and list it under Toolchain above.
