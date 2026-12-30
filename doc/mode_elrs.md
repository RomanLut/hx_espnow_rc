# Mode ELRS

<img src="elrs-lua-menu.png" width="220" alt="ExpressLRS Lua menu on a Jumper radio showing active profile 8 and a 250 Hz packet rate">

The ESP32 works as an **ExpressLRS 4.x** transmitter for 2.4 GHz ExpressLRS receivers. Its built-in radio generates LoRa packets without an additional radio chip.

The transmitter supports the following 2.4 GHz LoRa modes.

- 50 Hz
- 100 Hz Full
- 150 Hz
- 250 Hz (default)
- 333 Hz Full
- 500 Hz

The packet rate defines which switch modes are available. See [switch modes](#switch-modes).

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

# Switch modes

Full packet rates send more channel data in each packet: channels 5 and above have the same 10-bit resolution as the sticks, and up to 16 channels are available. The other packet rates have shorter packets.

Channels 1 to 4 have 10 bits in all modes. They are sent in every packet, except in `16CH` mode. The other channels depend on the mode.

| Packet rate | `elrs_switch_mode` | Channels | Resolution of the other channels | Sent |
| --- | --- | --- | --- | --- |
| 50, 150, 250, 500 | `"WIDE"` (default) | 12 | Channel 5: 2 positions. Channels 6 to 12: 64 positions | Channel 5 in every packet, the others in turn |
| 50, 150, 250, 500 | `"HYBRID"` | 12 | Channel 5: 2 positions. Channels 6 to 11: 6 positions. Channel 12: 16 positions | Channel 5 in every packet, the others in turn |
| 100, 333 (Full) | `"8CH"` (default) | 8 | 10 bits | Every packet |
| 100, 333 (Full) | `"12CH"` | 12 | 10 bits | Channels 5 to 8 and 9 to 12 in turn |
| 100, 333 (Full) | `"16CH"` | 16 | 10 bits | Channels 1 to 8 and 9 to 16 in turn |

- Channel 5 is for arming in all modes. The receiver also gets its state in every packet.
- Channels which are not sent do not follow the RC controller. After the mode is changed, they can keep their last value until the receiver is restarted. ExpressLRS receivers use channels 14 to 16 for arming state, link quality and RSSI, except in `16CH` mode, where they are ordinary channels.
- In `16CH` mode the receiver also gets channel 16, which selects the profile of the [JR module](tx_external_module.md).
- Full packets are longer. Use Full only if you need more resolution or channels: according to ExpressLRS sensitivity data, 250 Hz has longer range than 333 Hz Full, and 150 Hz has the same range as 100 Hz Full with lower latency.
- If the mode does not belong to the packet rate, `"WIDE"` and `"8CH"`, `"HYBRID"` and `"16CH"` replace each other. `"12CH"` is replaced with `"WIDE"`.

Example of a profile with 16 channels:
```json
{
    "transmitter_mode" : "ELRS",
    "elrs_phrase" : "my binding phrase",
    "elrs_rate" : 333,
    "elrs_switch_mode" : "16CH",
    "elrs_power" : 100
}
```

# Parameters

On the JR module with CRSF input, use the [ExpressLRS Lua menu](lua_expresslrs.md) to edit the active profile from EdgeTX. Set the binding phrase in the profile file.

| Parameter | Allowed values | Default | Description |
| --- | --- | --- | --- |
| `elrs_phrase` | String | Required | The binding phrase must match the receiver’s phrase. |
| `elrs_rate` | `50`, `100`, `150`, `250`, `333`, `500` | `250` | Packet rate in Hz. `100` and `333` are Full rates. Power cycle the receiver after changing it. |
| `elrs_power` | `1`, `10`, `25`, `50`, `100`, `130` | `100` | Transmitter power in mW. |
| `elrs_switch_mode` | `"WIDE"`, `"HYBRID"`, `"8CH"`, `"12CH"`, `"16CH"` | `"WIDE"`, or `"8CH"` with a Full packet rate | ExpressLRS [switch mode](#switch-modes). |
| `elrs_telemetry` | `"STD"`, `"OFF"`, `2`, `4`, `8`, `16`, `32`, `64`, `128` | `"STD"` | How often the transmitter pauses for receiver telemetry. `"STD"` is 1:16 at 50 Hz, 1:32 at 100 and 150 Hz, 1:64 at 250 Hz, 1:128 at 333 and 500 Hz. |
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

Supported CRSF baud rates: **400000** (recommended and default), **115200**, **921600** and **1870000**. At 115200 baud, the radio sends only 62 channel updates per second. Use 400000 baud for an ExpressLRS link of 250 Hz or faster.

# Telemetry

With SBUS input, the module converts supported CRSF telemetry from the flight controller to S.Port for the radio. With CRSF input, it forwards CRSF frames from the flight controller to the radio unchanged.

Telemetry is also shared over the **HC-06** Bluetooth module as CRSF, together with link statistics and [channels](#channels-over-bluetooth).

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

## Channels over Bluetooth

Applications such as [Telemetry Viewer](https://github.com/RomanLut/android-taranis-smartport-telemetry) can show RC channels. The module sends them over HC-06 as a CRSF channels frame, about 4 times per second, after each link statistics frame. If `usb_serial_telemetry_output` is enabled, all this data goes to USB serial instead.

Values are the ones which the flight controller gets from an ExpressLRS 4.x receiver over CRSF, not the ones which come from the RC controller:

- Resolution and number of channels depend on the [switch mode](#switch-modes). For example, channel 5 has only 2 positions with `"WIDE"` and `"HYBRID"`.
- Channels which are not sent in the current mode are 0, about 880 us.
- Channel 14 is arming state, channel 15 is link quality, channel 16 is RSSI. In `16CH` mode they are ordinary channels.

The module calculates these values from the packets it has sent, so packets lost on the way are not taken into account. Channels are sent only while the receiver is connected and its Model ID matches. They are not sent if `elrs_telemetry` is `"OFF"`, because then the module does not know if the receiver is connected.

# Failsafe

If the module does not get channels from RC controller, it stops transmitting. The receiver detects failsafe in about 1 second. Configure failsafe in the receiver or in the flight controller, and check it without propellers before the first flight.

# LED

- on: transmitting
- slow blinking: no channels from RC controller
- fast blinking: not transmitting, error in the profile. See **errorLog.txt**

# ExpressLRS Lua script

The JR module supports the official ExpressLRS Lua script over CRSF. Open **Tools → ExpressLRS** to edit protocol settings. See [ExpressLRS Lua menu](lua_expresslrs.md).

# License

Library **lib/hx_elrs_tx** is licensed under GPL-3.0, because it is based on ExpressLRS protocol. Firmware which includes it has to be distributed under the terms of GPL-3.0.
