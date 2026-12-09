# Pet Robot — OLED Eyes (`esp32s3`)

ESP-IDF firmware that prints chip info and animates expressive eyes on a 128×64 I²C OLED display (`SSD1306`, address `0x3C`).

## Hardware wiring

| OLED pin | ESP32-S3 |
| --- | --- |
| `VCC` | `3V3` |
| `GND` | `GND` |
| `SDA` | `GPIO 8` |
| `SCL` | `GPIO 9` |

## Prerequisites

- ESP-IDF (`v6.1.1` configured in `.vscode/settings.json` at `~/.espressif/v6.1.1/esp-idf`)
- ESP32-S3 connected over USB

## Run

1. Load the ESP-IDF environment installed by Espressif Installation Manager:

   ```sh
   . "$HOME/.espressif/tools/activate_idf_v6.1.1.sh"
   export ESP_IDF_VERSION=6.1.1 IDF_COMPONENT_MANAGER=0
   ```

   This firmware uses only the components bundled with ESP-IDF.

2. Enter the firmware directory:

   ```sh
   cd eyes
   ```

3. Build, flash, and open the serial monitor:

   ```sh
   idf.py -B build-eyes build flash monitor
   ```

   The build directory `build-eyes` is created inside `eyes`.

   Exit the serial monitor with `Ctrl+]`.

### Useful commands

- **Find the current serial port** if auto-detection doesn't pick your board.

  ```bash
  ls /dev/cu.usb*
  ```

  macOS assigns the suffix, and it can change when you reconnect the board.
  Replace `/dev/cu.usbmodemXXXX` below with the full path printed by the command.

  ```sh
  idf.py -B build-eyes -p /dev/cu.usbmodemXXXX flash monitor
  ```

- **Build only**

  ```bash
  idf.py -B build-eyes build
  ```

- **Monitor serial output only**

  ```bash
  idf.py -B build-eyes monitor
  ```

- **Set target** (already configured as `esp32s3` in `sdkconfig`):

  ```sh
  idf.py -B build-eyes set-target esp32s3
  ```

- **Clean build**:

  ```sh
  idf.py -B build-eyes fullclean
  ```

- **Configure project**:

  ```sh
  idf.py -B build-eyes menuconfig
  ```
