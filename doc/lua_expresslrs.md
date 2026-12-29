# ExpressLRS Lua menu

<img src="elrs-lua-menu.png" width="220" alt="ExpressLRS Lua menu on a Jumper radio showing active profile 8 and a 250 Hz packet rate">

The [JR module](tx_external_module.md) supports the [official ExpressLRS Lua tool](https://github.com/ExpressLRS/Lua/releases) over CRSF, including the older `elrs.lua` script. The script runs on the handset. The module supplies the menu. SBUS and the DIY transmitter do not provide this interface.

For link statistics on Jumper T-Lite there is another script, see [Link statistics](lua_telemetry.md).

## Settings

1. Select **CRSF** for the external module in EdgeTX. Use 400000 baud. Wait for [CH16 to select a profile](tx_external_module.md#profile-selection-with-ch16).
2. Open **Tools → ExpressLRS**. **Active Prof.** shows the number selected by CH16, for example `8`. This field is read-only.
3. Edit the settings of the active [ELRS profile](mode_elrs.md#parameters).
4. **Disarm the model and lower CH5.** The module saves the settings 3 seconds after the last change and applies them, as ExpressLRS does. This interrupts the radio link for a moment. Do not power off earlier. While CH5 is high, nothing is saved and the header shows **Lower CH5 to save**.

| Menu item | Effect |
| --- | --- |
| Packet Rate | 50, 100 Full, 150, 250, 333 Full or 500 Hz. A connected receiver is told to change the rate too. Power cycle it if it does not reconnect. |
| Telem Ratio | Std, Off or a fixed ratio from 1:2 to 1:128. |
| TX Power | 1, 10, 25, 50, 100 or 130 mW. |
| Switch Mode | Wide or Hybrid. With Full packet rates: 8ch, 16ch Rate/2 or 12ch Mixed. See [switch modes](mode_elrs.md#switch-modes). |
| Model ID | -1 disables Model Match. Otherwise choose 0–63 to match the receiver. |
| Freq Trim | Crystal correction in ppm, from -100 to 100. |

Only an active ELRS profile exposes the six radio settings. The module saves them in the active `profileN.json`. The binding phrase stays in the profile and is never sent to the handset. Use Configuration mode to set it before using a new ELRS profile.

**Switch Mode** offers only the modes of the selected packet rate. The list changes after you confirm **Packet Rate**. Wide becomes 8ch and Hybrid becomes 16ch Rate/2 with a Full packet rate, and the other way around. 12ch Mixed becomes Wide.

The module silently ignores unsupported parameters and out-of-range values.

## Enable WiFi

With an ELRS profile active, open **Tools → ExpressLRS → WiFi Connectivity → Enable WiFi**. Disarm the model, lower CH5 and confirm within 15 seconds. The JR module restarts directly in [Configuration mode](mode_configuration.md) using profile 10. This interrupts the radio link. Changed settings are saved before the restart.

Connect to the module’s WiFi network (default `hxrct`) and open [192.168.4.1](http://192.168.4.1/). Power cycle the module to resume the profile selected by CH16.
