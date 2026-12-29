# External transmitter module for Jumper T-Lite

This is external transmitter module for Jumper T-Lite.

In general, can be built for any RC controller with SBUS or CRSF output.

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/ExternalModule.jpg "Transmitter module")

# How to build

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/transmitter_connections.jpg "Transmitter module connections")


# Parts list
- 3D Printed parts https://www.thingiverse.com/thing:4948833
- ESP32 DevkitC U32 or ESP32 Devkit V1 
- HC-06 bluetooth module
- DC-DC Mini360 module
- Resistors: 10K, 1K, 220Ohm, 100Ohm
- Schottky diode <0.4V drop voltage: 1n5817 or SS16 or other
- Yellow LED 3mm
- SMA to U.FL wire
- ZL307-1X8 connector
- 4x M2.5x3 bolts


# Building guide
Print base and two insets:

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build1.jpg "Build step")

Glue insets inside base part:

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build2.jpg "Build step")

Assembly should fit External module bay with connector:

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build3.jpg "Build step")

Print main part and cover. Paint letters on cover:

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build4.jpg "Build step")


Glue main part to base:

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build5.jpg "Build step")

Prepare ESP32 module. If you are using module without U.FL connector, remove internal antena leaving only two pins for soldering antena extension wire.

ESP module buttons will not be accessible inside shell. Some modules from Aliexpress are known to be defective. If your ESP32 module does not enter programming mode automatically during USB programming, add 1uF capacitor between EN and GND (look at bottom left corner):

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build6.jpg "Build step")


Cut all pins at bottom:
![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build7.jpg "Build step")

Solder resistors and wires to ZL307 connector:

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build8.jpg "Build step")

We are going to glue connector to shell inplace. Apply capton type to transmitter to avoid gluing module to transmitter:

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build9.jpg "Build step")

Put shell and connector to External Module bay:

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build10.jpg "Build step")


Glue with epoxy:

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build11.jpg "Build step")
![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build12.jpg "Build step")

Glue Yellow LED to cover. Solder 220Ohm resistor to +:

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build13.jpg "Build step")


Prepare bluetooth module. We need naked HC-06 module:

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build14.jpg "Build step")

We need separate bluetooth module because internal ESP32 BLE/bluetooth support can not ensure reliable simultaneous Wifi and Bluetooth communication.

Prepare DC-DC module. Set output voltage to 5V before soldering everything together.

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build15.jpg "Build step")

Solder everything together according to connections diagram. Use capton type to isolate parts. 

Note that DC-DC output is connected through diode to LDO regulator input on ESP32 board, not to 5V pin, because 5V pin is directly connected to USB +5V rail. We need to pass voltage to LDO AFTER diode on ESP32 board. Otherwise DC-DC would output voltage to USB connector.

![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build16.jpg "Build step")
![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build17.jpg "Build step")

Double-check all connections. Use M2.5 bolts to fix cover on the main part:
                              
![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build18.jpg "Build step")

Flash module with Examples/tx_external_module/

Upload filesystem Examples/tx_external_module/ (on the left side of the screen in PlatformIO IDE, select PlatformIO -> Upload filesystem image)

Configure T-Lite to output CRSF or SBUS (normal SBUS => inverted uart). Module detects protocol automatically. Both work with the same wiring.

| | CRSF | SBUS |
|---|---|---|
| Channels | S.Port pin | SBUS pin |
| Telemetry to RC controller | S.Port pin, CRSF | S.Port pin, Smartport |
| Baudrate | **400000 (recommended, default)**, 115200, 921600 or 1870000. Higher ones are not supported | 100000 |

Use CRSF at 400000. Channels and telemetry work at all four baudrates, but at 115200 the RC controller sends channels only 62 times per second. ExpressLRS 250 Hz needs 400000. 921600 and 1870000 also work, but they do not make a 250 Hz link faster.

If protocol or baudrate is changed in RC controller, module switches to it in 1-3 seconds.


![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/build19.jpg "Build step")
![alt text](https://raw.githubusercontent.com/RomanLut/hx_espnow_rc/main/doc/ExternalModule.jpg "Build step")

## ExpressLRS Lua menu

The JR module supports the [official ExpressLRS Lua tool](https://github.com/ExpressLRS/Lua/releases) over CRSF, including the older `elrs.lua` script. The script runs on the handset. The module supplies the menu. SBUS and the DIY transmitter do not provide this interface.

1. Select **CRSF** for the external module in EdgeTX. Use 400000 baud. Wait for CH16 to select a profile.
2. Open **Tools → ExpressLRS**. **Active Prof.** shows the number selected by CH16, for example `8`. This field is read-only.
3. Edit the settings of the active [ELRS profile](mode_elrs.md#parameters).
4. **Disarm the model and lower CH5.** The module saves the settings 3 seconds after the last change and applies them, as ExpressLRS does. This interrupts the radio link for a moment. Do not power off earlier. While CH5 is high, nothing is saved and the header shows **Lower CH5 to save**.

| Menu item | Effect |
| --- | --- |
| Packet Rate | 50, 150, 250 or 500 Hz. A connected receiver is told to change the rate too. Power cycle it if it does not reconnect. |
| Telem Ratio | Std, Off or a fixed ratio from 1:2 to 1:128. |
| TX Power | 1, 10, 25, 50, 100 or 130 mW. |
| Switch Mode | Wide or Hybrid. |
| Model ID | -1 disables Model Match. Otherwise choose 0–63 to match the receiver. |
| Freq Trim | Crystal correction in ppm, from -100 to 100. |

Only an active ELRS profile exposes the six radio settings. The module saves them in the active `profileN.json`. The binding phrase stays in the profile and is never sent to the handset. Use Configuration mode to set it before using a new ELRS profile.

### Enable WiFi

With an ELRS profile active, open **Tools → ExpressLRS → WiFi Connectivity → Enable WiFi**. Disarm the model, lower CH5 and confirm within 15 seconds. The JR module restarts directly in [Configuration mode](mode_configuration.md) using profile 10. This interrupts the radio link. Changed settings are saved before the restart.

Connect to the module’s WiFi network (default `hxrct`) and open [192.168.4.1](http://192.168.4.1/). Power cycle the module to resume the profile selected by CH16.

## Link statistics

Telemetry script shows quality of the link, lost packets and MAVLink counters on the RC controller. See [Link statistics](lua_telemetry.md).

# Profile selection with CH16

Module can work in multiple modes. Mode is configured in profile. Profile is selected depending on CH16 value from RC Controller. Configure CH16 mixer to output constant value in OpenTX (use MAX with Weight 0 and adjust Offset).

There are 10 profiles. Profile 10 is reserved for Configuration mode.

For example:

- 1000...1100 ( or -100%) - profile 1
- 1100...1200 ( or -80%) - profile 2
- 1200...1300 ( or -60%) - profile 3
- 1300...1400 ( or -40%) - profile 4
- 1400...1500 ( or -20%) - profile 5
- 1500...1600 ( or 0%) - profile 6
- 1600...1700 ( or +20%) - profile 7
- 1700...1800 ( or +40%) - profile 8
- 1800...1900 ( or +60%) - profile 9
- 1900...2000 ( or +80%) - profile 10 (Configuration mode)

See profiles https://github.com/RomanLut/hx_espnow_rc/blob/main/doc/tx_profiles.md

