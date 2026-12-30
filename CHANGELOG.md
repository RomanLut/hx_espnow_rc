# Changes

One version for all transmitters and receivers. Install the same version on both. Files are in [releases](https://github.com/RomanLut/hx_espnow_rc/releases), or [flash from the browser](https://romanlut.github.io/hx_espnow_rc/install.html).

## v1.2.0 (not released yet)

The first release with ready to flash firmware.

New:

- **ELRS mode** (experimental): the external module and DIY controller control ExpressLRS 4.x receivers, 2.4 GHz, with telemetry. Packet rates 50 to 500 Hz, including 100 Hz Full and 333 Hz Full with up to 16 channels. Telemetry over HC-06 includes RC channels as the flight controller gets them, for telemetry viewer applications. See [ELRS mode](doc/mode_elrs.md).
- **CRSF** from RC controller to the external module. SBUS or CRSF, baudrate and polarity are detected automatically.
- **MAVLink telemetry on the RC controller**: the external module translates MAVLink of INAV, ArduPilot or Betaflight to S.Port or CRSF sensors, so INAV Lua script works. On by default. See [MAVLink on the RC controller](doc/mode_hx_espnow_rc.md#mavlink-on-the-rc-controller).
- **Link statistics on Jumper T-Lite**: telemetry script shows quality, signal, noise, lost packets and MAVLink counters. See [Link statistics](doc/lua_telemetry.md).
- **Settings page** for a phone in configuration mode: profiles are edited in forms or as text.
- **BLE MAVLink mode**: ground station on a phone is connected over Bluetooth, with a key. See [BLE MAVLink mode](doc/mode_ble_mavlink.md).
- **ESP32-S3 receiver** with MAVLink over USB.
- **Receiver settings** in the browser installer. Set the Wi-Fi channel and key without rebuilding, or keep them during an update.
- PWM receiver: H-bridge motors with brake, low battery protection, beeps with motors.
- Version of the firmware is in the log, on the settings page, and is sent to RC controller over CRSF.

Changed:

- Transmitter and receiver lock to each other until power is off. After the transmitter is replaced, restart the receiver.

Fixed:

- SBUS input of the external module could stop after its buffer was full.
- Channel 16 at maximum selected a profile which does not exist.
- Link quality of received packets did not count lost packets, and was near 100% until the link was lost. It is **RXSI** (S.Port) or **TQly** (CRSF) on RC controller, and RSSI which receivers pass to the flight controller. Lower values than before are expected.
- Xiro Mini mode did not read the documented `drone` setting. Not tested with a drone.

When updating:

- Transmitter: update keeps profiles. Example profiles are written only if you select a new board.
- BLE MAVLink: the ground station has to support keys too.

Not tested yet:

- ELRS mode with a weak signal, and with receivers other than ExpressLRS 4.x.
- 100 Hz Full and 333 Hz Full on the external module and DIY controller. They were tested with a receiver using the test firmware `examples/test_esp32_elrs_tx`.
