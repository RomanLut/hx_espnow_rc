# BLE MAVLink (direct link to hx-esp32-cam-fpv GS)

Profile sends RC channels directly to the built-in Bluetooth of an Android-based **hx-esp32-cam-fpv** ground station (Oculus Go, Oculus Quest, Android phone), without the ESP32-S3 USB receiver (`rx_esp32s3_mavlink_rc_usb`).

No pairing is required. The transmitter is a BLE peripheral with a custom GATT service; the GS finds it by the service UUID and connects without bonding.

# Key and lock

The transmitter and the GS use the same key: `ble_key` in the transmitter profile, **GS Settings -> Wifi and UART Settings -> HXRC BLE Key** in the GS menu (shown when **Telemetry UART** is **Bluetooth HXRC**). Default is `0` on both sides. The GS connects only to a transmitter with its key.

The transmitter and the GS lock to each other on the first connection:
* The transmitter accepts only that GS until it is powered off. Another GS with the same key is disconnected and does not try to connect.
* The GS connects only to that transmitter until the GS app is restarted or the key is changed in the menu. Another transmitter switched on nearby does not take over the link, also after the link is lost and restored.

Use different keys when several pilots fly with BLE transmitters in one place, so each GS connects to its own transmitter on the first connection.

The link is bidirectional:
* transmitter -> GS: Mavlink 2 `RC_CHANNELS_OVERRIDE`, 50 packets/sec by default.
* GS -> transmitter: telemetry from the air unit (flight controller telemetry stream). It is output to the HC-06 port, or to USB serial if `usb_serial_telemetry_output` is enabled, as in the `ESPNOW` mode.

# Channel mapping

Channels 1...15 are sent as is. Channel 16 contains BLE link quality: `1000 + quality% * 10` (`-95 dBm` = 0%, `-45 dBm` = 100%), the same way as the ESP-NOW USB receiver puts RSSI into channel 16.

RC packets are not sent while the transmitter has no valid channels (e.g. SBUS input is lost in the external module), so the flight controller sees an RC link loss.

# GS setup

In the GS menu select **GS Settings -> Wifi and UART Settings -> Telemetry UART -> Bluetooth HXRC**. The GS scans for the transmitter and connects automatically, also after the link is lost.

*Note: "Auto" never selects Bluetooth.*

Android 12+ asks for Bluetooth permissions on first use; older Android versions need the location permission, which the GS already requests for Wi-Fi.

# Profile

Example **profileX.json**:
```json
{
    "transmitter_mode" : "BLEMAVLINK",
    "ble_name" : "HXRC",
    "packet_rate" : 50
}
```

`ble_name` - Bluetooth device name, optional, default `HXRC`. The GS finds the transmitter by the service UUID, not by the name.

`ble_key` - key, `0`...`99`, optional, default `0`. Must match **HXRC BLE Key** in the GS menu.

`packet_rate` - RC packets per second, optional, 1...100, default 50.

`usb_serial_telemetry_output`, `usb_serial_baudrate` - output GS telemetry to USB serial instead of the HC-06 port, see `ESPNOW` mode.

# Protocol

GATT service `48585243-0001-4b5a-9a3e-6d1f2a7b0e51`:
* `48585243-0002-4b5a-9a3e-6d1f2a7b0e51` - notify, transmitter -> GS byte stream.
* `48585243-0003-4b5a-9a3e-6d1f2a7b0e51` - write without response, GS -> transmitter byte stream.
* `48585243-0004-4b5a-9a3e-6d1f2a7b0e51` - write, authentication. The GS writes 5 bytes right after connecting, before it subscribes to notifications: protocol version (`1`), key (uint16 LE), GS device id (uint16 LE, nonzero). The transmitter disconnects a GS with another version, key or device id (if it is already locked), and a GS which does not authenticate within 5 seconds. RC frames are sent, and telemetry is accepted, only after authentication.

Advertising carries manufacturer data with company id `0xFFFF`: protocol version (`1`), key (uint16 LE), id of the GS the transmitter is locked to (uint16 LE, `0` = not locked). The GS uses it to skip transmitters with another key or locked to another GS without connecting.

Transmitter and GS must both support the same protocol version: a GS without key support does not connect to this firmware, and this GS does not connect to older transmitter firmware.

The GS requests MTU 247, so every RC packet is sent in one notification, and high connection priority (11.25...15ms interval). After the GS subscribes to notifications, the transmitter requests a 7.5...10ms interval, which overrides it where Android accepts the request.

Measured with Oculus Go and ESP32-WROOM32 (`test_esp32_devkit_ble_mavlink`): the Go grants a 10ms interval, the GS receives 50 RC packets/sec with no losses, interval between packets is 20ms median, 30ms at 99th percentile, 40ms max. GS -> transmitter telemetry was tested at 5 KB/s without losses.

# Test firmware

`examples/test_esp32_devkit_ble_mavlink` runs this mode on a bare ESP32 devkit with synthetic channels (CH1-CH4 sweep) and prints link statistics to the serial port.
