# BLE MAVLink (direct link to hx-esp32-cam-fpv GS)

Profile sends RC channels directly to the built-in Bluetooth of an Android-based **hx-esp32-cam-fpv** ground station (Oculus Go, Oculus Quest, Android phone), without the ESP32-S3 USB receiver (`rx_esp32s3_mavlink_rc_usb`).

No pairing is required. The transmitter is a BLE peripheral with a custom GATT service; the GS finds it by the service UUID and connects without bonding.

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

`packet_rate` - RC packets per second, optional, 1...100, default 50.

`usb_serial_telemetry_output`, `usb_serial_baudrate` - output GS telemetry to USB serial instead of the HC-06 port, see `ESPNOW` mode.

# Protocol

GATT service `48585243-0001-4b5a-9a3e-6d1f2a7b0e51`:
* `48585243-0002-4b5a-9a3e-6d1f2a7b0e51` - notify, transmitter -> GS byte stream.
* `48585243-0003-4b5a-9a3e-6d1f2a7b0e51` - write without response, GS -> transmitter byte stream.

The GS requests MTU 247, so every RC packet is sent in one notification, and high connection priority (11.25...15ms interval). After the GS subscribes to notifications, the transmitter requests a 7.5...10ms interval, which overrides it where Android accepts the request.

Measured with Oculus Go and ESP32-WROOM32 (`test_esp32_devkit_ble_mavlink`): the Go grants a 10ms interval, the GS receives 50 RC packets/sec with no losses, interval between packets is 20ms median, 30ms at 99th percentile, 40ms max. GS -> transmitter telemetry was tested at 5 KB/s without losses.

# Test firmware

`examples/test_esp32_devkit_ble_mavlink` runs this mode on a bare ESP32 devkit with synthetic channels (CH1-CH4 sweep) and prints link statistics to the serial port.
