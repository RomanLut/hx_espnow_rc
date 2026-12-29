# Link statistics on Jumper T-Lite

<img src="lua-telemetry.png" width="600" alt="Three pages of the script: link, packets, MAVLink">

Telemetry script **hxrc.lua** shows statistics of the link between the [external module](tx_external_module.md) and the receiver. It works with CRSF and with SBUS (S.Port telemetry). You do not have to discover sensors.

It is made for EdgeTX and 128x64 screens. Color screens are not supported.

To change settings of ELRS mode, use the official ExpressLRS script. See [ExpressLRS Lua menu](lua_expresslrs.md).

## Installation

1. Flash the external module with firmware of the same version.
2. Connect the RC controller to PC, select **USB Storage**. Copy [lua/SCRIPTS/TELEMETRY/hxrc.lua](../lua/SCRIPTS/TELEMETRY/hxrc.lua) to **/SCRIPTS/TELEMETRY/** on the SD card.
3. In the model settings, open page **DISPLAY**. Set a free screen to **Script** and select **hxrc**.

## Keys

| Key | Short press | Long press (EdgeTX) |
|---|---|---|
| **DOWN** | next page | next telemetry screen. On the main screen: open telemetry |
| **UP** | previous page | previous telemetry screen |
| **EXIT** | the first page | close telemetry |

On RC controllers without **UP** and **DOWN**, pages are changed with the scroll wheel.

## Values

**UP** is the link from the RC controller to the model, **DOWN** is the link from the model.

| Value | Meaning |
|---|---|
| **LQ %** | Link quality. Blinks below 50 |
| **RSSI**, **Noise** | dBm |
| **SNR** | dB. Blinks below 10 |
| **Pkt/s**, **Lost/s** | Packets per second |
| **Total**, **Lost** | Packets since the first connection |
| **Resent** | Repeated telemetry packets of the receiver |
| **CRC err** | Damaged packets |
| **B/s** | Telemetry, bytes per second |
| **Received** | MAVLink messages from the flight controller |
| **Converted** | Messages which are [converted to sensors](mode_hx_espnow_rc.md#mavlink-on-the-rc-controller) |
| **Ignored** | Other messages. They are not checked for errors, so the number is approximate |

- UP packet is lost if it is not acknowledged. The packet could be received, but the answer was lost.
- UP **RSSI**, **Noise** and **SNR** are not available with receivers based on ESP8266.
- In [ELRS mode](mode_elrs.md), only quality, RSSI and SNR are available. Other modes do not have statistics.

## Messages

| Message | What to do |
|---|---|
| **NO LINK** | The module works, but there is no connection to the receiver |
| **NO DATA** | The module does not send telemetry. Check that external module is on, and its firmware is up to date |
| **Update the script or firmware** | Versions do not match |
| **Conversion is off** | Enable the shown parameter in the [profile](mode_hx_espnow_rc.md#parameters) |

After CRSF is changed to SBUS or back, restart the RC controller if the script shows **NO DATA**.
