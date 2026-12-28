### Files

The easiest way to flash is [from the browser](https://romanlut.github.io/hx_espnow_rc/install.html). It flashes the latest release.

- `*-full.bin` - ESP32 and ESP32-S3, the whole flash, write at `0x0`. It replaces profiles of a transmitter with the examples.
- `*.bin` of ESP32 and ESP32-S3 - update only, write at `0x10000`. Profiles are kept.
- `*.bin` of ESP8266 (`rx_esp01_*`, `rx_d1_mini_*`) - write at `0x0`.

Select **Set channel and key** in the browser installer to configure a receiver. Use the same Wi-Fi channel and key in the transmitter profile. **Keep settings** preserves them on updates unless you erase the board. Blank receivers default to channel 3 and key 0.

Transmitter firmware includes parts under GPL-3.0, so these files are distributed under GPL-3.0. Sources are in this release.
