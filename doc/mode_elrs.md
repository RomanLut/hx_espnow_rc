# Mode ELRS

<img src="elrs-lua-menu.png" width="220" alt="ExpressLRS Lua menu on a Jumper radio showing active profile 8 and a 250 Hz packet rate">

The ESP32 works as an **ExpressLRS 4.x** transmitter for 2.4 GHz ExpressLRS receivers. Its built-in radio generates LoRa packets without an additional radio chip.

The transmitter supports the following 2.4 GHz LoRa modes.

- 50 Hz
- 150 Hz
- 250 Hz (default)
- 500 Hz

All four packet rates support both `WIDE` (default) and `HYBRID` switch modes.

Example **profileX.json**:
```json
{
    "transmitter_mode" : "ELRS",
    "elrs_phrase" : "my binding phrase",
    "elrs_rate" : 250,
    "elrs_power" : 100
}
```

# Binding

Set the same binding phrase in the profile and in the receiver. Phrase of the receiver is set while flashing, or on the web page of the receiver. Binding with a button is not supported.

*Note: The phrase is stored in the profile as plain text. Do not publish the file with your phrase.*

# Parameters

On the JR module with CRSF input, use the [ExpressLRS Lua menu](tx_external_module.md#expresslrs-lua-menu) to edit the active profile from EdgeTX. Set the binding phrase in the profile file.

| Parameter | Allowed values | Default | Description |
| --- | --- | --- | --- |
| `elrs_phrase` | String | Required | The binding phrase must match the receiver’s phrase. |
| `elrs_rate` | `50`, `150`, `250`, `500` | `250` | Packet rate in Hz. Power cycle the receiver after changing it. |
| `elrs_power` | `1`, `10`, `25`, `50`, `100`, `130` | `100` | Transmitter power in mW. |
| `elrs_switch_mode` | `"WIDE"`, `"HYBRID"` | `"WIDE"` | ExpressLRS switch mode. |
| `elrs_telemetry` | `"STD"`, `"OFF"`, `2`, `4`, `8`, `16`, `32`, `64`, `128` | `"STD"` | How often the transmitter pauses for receiver telemetry. |
| `elrs_model_id` | `0` to `63` | Disabled | Enables Model Match. The receiver outputs channels only when its Model ID matches. |
| `elrs_frequency_trim` | `-100` to `100` | `0` | ESP32 crystal correction in ppm. Usually unnecessary. See [frequency correction](#frequency-correction). |

# Frequency correction

The transmitter measures the difference between its frequency and the frequency of the receiver. To see the recommended correction:

1. Connect to the receiver and wait for a minute or longer.
2. Without powering off the transmitter, select profile 10 (Configuration mode) and open the web page.
3. Open the same profile on the page. If a correction is useful, recommended value is shown below **Frequency correction**. Press the button, then **Save**.

The link works while the difference is below about 50 ppm. Smaller difference leaves more reserve. Drift from heating is about 5 ppm, so it is not compensated automatically.

If the receiver does not connect at all, try `-40` and `40`.

# Communication protocol

The [JR module](tx_external_module.md) communicates with the RC controller over **CRSF** or **SBUS**. It detects the protocol and the CRSF baud rate automatically.

Supported CRSF baud rates: **400000** (recommended and default), **115200**, **921600** and **1870000**. At 115200 baud, the radio sends only 62 channel updates per second. Use 400000 baud for a 250 Hz ExpressLRS link.

# Telemetry

With SBUS input, the module converts supported CRSF telemetry from the flight controller to S.Port for the radio. With CRSF input, it forwards CRSF frames from the flight controller to the radio unchanged.

Telemetry is also shared over the **HC-06** Bluetooth module as CRSF.

## CRSF

The radio receives flight controller telemetry and the following link statistics.

| CRSF sensor | Value |
|---|---|
| **1RSS**, **2RSS**, **RQly**, **RSNR** | Signal of transmitter at the receiver, dBm, %, dB |
| **ANT** | Active antenna of the receiver |
| **RFMD** | Packet rate |
| **TPWR** | Transmitter power |
| **TRSS**, **TQly**, **TSNR** | Signal of receiver at the transmitter. Measured by ESP32, **TRSS** is approximate |

## S.Port

With SBUS input, the radio receives the following S.Port sensors.

| S.Port sensor | Value |
|---|---|
| **RSSI** | Link quality at the receiver, % |
| **RXSS**, **RXSN** | Signal of transmitter at the receiver, dBm, dB |
| **TRSS**, **RXSI**, **SNR** | Signal of receiver at the transmitter, dBm, %, dB |
| **VFAS** | Battery voltage |
| **A2** | Battery current, 0.1A. 25.5A max |
| **Alt** | Altitude |

# Failsafe

If the module does not get channels from RC controller, it stops transmitting. The receiver detects failsafe in about 1 second. Configure failsafe in the receiver or in the flight controller, and check it without propellers before the first flight.

# LED

- on: transmitting
- slow blinking: no channels from RC controller
- fast blinking: not transmitting, error in the profile. See **errorLog.txt**

# ExpressLRS Lua script

The JR module supports the [official ExpressLRS Lua script](tx_external_module.md#expresslrs-lua-menu) over CRSF. Open **Tools → ExpressLRS** to edit protocol settings.

The module silently ignores unsupported parameters and out-of-range values.

# License

Library **lib/hx_elrs_tx** is licensed under GPL-3.0, because it is based on ExpressLRS protocol. Firmware which includes it has to be distributed under the terms of GPL-3.0.
