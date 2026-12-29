# Mode hx_espnow_rc

Profile is based on hx_espnow_rc RC system.

Example **profileX.json**:
```json
{
    "transmitter_mode" : "ESPNOW",
    "espnow_channel" : 3,
    "espnow_key" : 0,
    "espnow_long_range_mode" : false,
    "mavlink2sport" : true,
    "mavlink2crsf" : true,
    "ap_name" : "hxrct",
    "ap_password" : ""
}
```

Profile to be used with receivers:
- Servo/PWM output receiver: https://github.com/RomanLut/hx_espnow_rc/blob/main/doc/rx_d1_mini_pwm.md
- ESP-01 based SBUS receiver: https://github.com/RomanLut/hx_espnow_rc/blob/main/doc/rx_esp01_sbus.md
- D1 Mini based SBUS receiver: https://github.com/RomanLut/hx_espnow_rc/blob/main/doc/rx_d1_mini_sbus.md
- ESP32 based SBUS receiver: https://github.com/RomanLut/hx_espnow_rc/blob/main/doc/rx_esp32_sbus.md
- and all other rx_*** 

## Receiver settings

1. Select the receiver in the [browser installer](https://romanlut.github.io/hx_espnow_rc/install.html) and choose **Set channel and key**.
2. Select a Wi-Fi channel from 1 to 13. Use the suggested key, tap **Generate random key**, or enter a value from 0 to 65535. Avoid the shared default key 0 when flying near other pilots.
3. Record both values before flashing. The installer generates the settings block in your browser and writes it alongside the firmware.
4. On the transmitter, select [profile 10](mode_configuration.md). Open **Profiles**, choose the ESP-NOW profile, and enter the same **Wi-Fi channel** and **Key**. Tap **Save**, then select that profile on the transmitter.

For updates, choose **Keep settings** and leave **Erase device** off. To change the settings, flash again with **Set channel and key**. If the receiver has no valid settings block, it uses the defaults from `rx_config.h` (channel 3 and key 0 in distributed builds).

On ESP32, use the browser installer or the full image for the first upgrade from older firmware. An application-only update does not install the new partition table.

# Parameters

**espnow_channel** - Wifi channel to use

**espnow_key** - 16-bit value used to match the transmitter and receiver. Use the same nonzero value on both devices.

Transmitter and receiver lock to each other: each accepts only the first device it hears with the right key, until it is powered off. To use another transmitter with the same key, power cycle the receiver.

**espnow_long_range_mode** - enable or disable ESP-NOW Long Range mode

**mavlink2sport** - translate MAVLink telemetry to S.Port sensors if RC controller is connected with SBUS. Default is `true`. See [below](#mavlink-on-the-rc-controller).

**mavlink2crsf** - translate MAVLink telemetry to CRSF sensors if RC controller is connected with CRSF. Default is `true`.

Both parameters are used in **External transmitter module** only. **DIY RC controller** ignores them.

**ap_name** - Wifi access point name. Specify `""` to disable AP.

**ap_password** - AP password. Specify `""` to disable password.

*Note: Wifi AP is not used currently, until Web configuration is implemented.*

# Telemetry

Telemetry stream is transparent, is output to bluetooth, bidirectional, ~57kBit. Suitable for Mavlink, LTE, CRSF, MCP.

## MAVLink on the RC controller

**External transmitter module** recognises MAVLink 1 and 2 in the telemetry stream and translates it to the sensors which INAV sends over S.Port or CRSF. The goal is to use [INAV Lua script](https://github.com/iNavFlight/OpenTX-Telemetry-Widget) with receivers which pass MAVLink (rx_\*_mavlink_rc, or any other receiver with the telemetry port connected to MAVLink port of flight controller). Bluetooth and USB still get the original stream.

1. Enable MAVLink telemetry in the flight controller, on the port which is connected to the receiver.
2. Power on the model. Wait for GPS fix, then discover sensors in the RC controller. If the model was used with the other protocol before, delete old sensors first: the script selects CRSF if there is a sensor **FM**.
3. Restart the script or the RC controller. The script looks for sensors only when it starts.

| Value | S.Port sensor | CRSF sensor |
|---|---|---|
| Flight mode, arming | **Tmp1** | **FM** |
| Satellites, fix, home | **Tmp2** | **Sats** |
| Position | **GPS** | **GPS** |
| Ground speed | **GSpd** | **GSpd** |
| Course over ground | **0450** | **Hdg** |
| Distance to home | **0420** | computed by the script |
| Altitude above home | **Alt** | **Alt** |
| GPS altitude above sea level | **GAlt** | - |
| Vertical speed | **VSpd** | **VSpd** |
| Airspeed, if there is a sensor | **ASpd** | **ASpd** |
| Heading | **Hdg** | **Yaw** |
| Pitch, roll | **0430**, **0440** | **Ptch**, **Roll** |
| Battery voltage | **VFAS** | **RxBt** |
| Cell voltage | **A4** | - |
| Current | **Curr** | **Curr** |
| Battery | **Fuel**, remaining % | **Capa**, used mAh |

Notes:
- With CRSF, set **Battery Capacity** in the script: it computes % from mAh.
- With CRSF, **RxBt** and **Curr** show the battery of the flight controller instead of **A1** and **A2**, and **FM** shows the flight mode instead of the profile.
- **Yaw** looks negative above 180 degrees. This is what the script expects.
- MAVLink of INAV does not contain some states: heading hold, home reset and horizon mode of a multirotor (shown as angle). "Not ready to arm" is known only from OSD messages of INAV, or if there is no GPS fix.
- INAV sends attitude 2 times per second by default. Increase `mavlink_extra1_rate` for a smoother horizon.
- ArduPilot and Betaflight are translated too, but modes which INAV does not have are shown as the nearest one.

## Sensors of the module

Additionally, the following Smartport telemetry is generated by **external transmitter module** in **hx_espnow_rc** profile, if it is connected to RC controller with SBUS protocol:

**RSSI** - 0..100. Computed link quality. Shows how many packets are acknowledged by Slave on Master. 

**TRSS** - received signal strength in Dbm. Shows how well Master hears Slave ( telemetry from slave ).

**5250** - **NOIS** - Noise floor in Dbm, sensed by Master.

**5251** - **SNR** - Signal to noise ratio in Db, sensed by Master.

**5252** - **RXSI** 0..100. Computed link quality. Shows how many packets are acknowledged by Master on Slave.

**5253** - **RXSS**[^note1] - Received signal strength in Dbm on Slave. Shows how well Slave hears Master ( control packets and upcoming telemetry from Master ).

**5254** - **RXNF**[^note1] - Noise floor in Dbm, sensed by Slave.

**5255** - **RXSN**[^note1] -  Signal to noise ratio in Db, sensed by Slave.

**R9PW** - TX power in mW

**5256** - Current profile id

**5260** - **CycT** Debug: Cycle time in ms

**5261** - **Rate** Debug: Wifi rate

**5262** - **PktR** Debug: Successfull packet rate from Master to Slave, packets/second.

**A1** - Value passed from Slave, if any.

**A2** - Value passed from Slave, if any.

With CRSF protocol, the same values are shown as standard CRSF sensors:

| CRSF sensor | Value |
|---|---|
| **RQly** | **RSSI** |
| **1RSS**, **2RSS** | **RXSS**[^note1] |
| **RSNR** | **RXSN**[^note1] |
| **TPWR** | **R9PW** |
| **TRSS** | **TRSS** |
| **TQly** | **RXSI** |
| **TSNR** | **SNR** |
| **RxBt** | **A1** / 10 |
| **Curr** | **A2** / 10 |
| **FM** | Current profile |

Noise floor and debug values are not available with CRSF.

[^note1]: **RXSS**, **RXNF** and **RXSN** are available only if receiver is based on ESP32. These values are 0, if receiver is based on ESP8266. 


# hx_espnow_rc in LR mode

Profile to be used with:
- ESP32 based SBUS receiver: https://github.com/RomanLut/hx_espnow_rc/blob/main/doc/esp32_sbus.md
- and other esp32-based rx_***

Note that receiver should be flashed with LR mode enabled `#define USE_LR_MODE true`

To enable LR mode, add parameter to profile json:
``
    "espnow_long_range_mode" : true,
``
