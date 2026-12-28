# Transmitter profiles

Each profile selects a transmitter mode and stores its settings. Use **profiles 1–9** for your models and **profile 10** for [configuration](mode_configuration.md).

## Modes

Choose a mode and copy its `transmitter_mode` value into your profile. The mode guides explain the remaining settings.

| Mode guide | `transmitter_mode` | What it does | Example profile |
| --- | --- | --- | --- |
| [ESP-NOW RC](mode_hx_espnow_rc.md) | `ESPNOW` | Control an hx_espnow_rc receiver and receive telemetry. | [ESP-NOW JSON](../examples/tx_external_module/data/profile1.json) |
| [ExpressLRS 4.x](mode_elrs.md) | `ELRS` | Control 2.4 GHz ExpressLRS receivers with the ESP32 radio. Experimental. | [ExpressLRS JSON](../examples/tx_external_module/data/profile8.json) |
| [BLE gamepad](mode_ble_gamepad.md) | `BLEGAMEPAD` | Use the transmitter as a Bluetooth joystick on a PC or Android device. | [Gamepad JSON](../examples/tx_external_module/data/profile4.json) |
| [BLE MAVLink](mode_ble_mavlink.md) | `BLEMAVLINK` | Send RC channels directly to the hx-esp32-cam-fpv ground station on Android or Oculus without pairing. | [MAVLink JSON](../examples/tx_external_module/data/profile7.json) |
| [Xiro Xplorer Mini](xiromini/mode_xiromini.md) | `XIROMINI` | Fly a Xiro Xplorer Mini quadcopter. | [Xiro JSON](../examples/tx_external_module/data/profile3.json) |
| [KY FPV](kyfpv/mode_kyfpv.md) | `KYFPV` | Control drones that work with the KY FPV app. | [KY FPV JSON](../examples/tx_external_module/data/profile5.json) |
| [Configuration](mode_configuration.md) | `CONFIG` | Connect over Wi-Fi to edit profiles and manage files. | [Configuration JSON](../examples/tx_diy_controller/data/profile10.json) |

## Profile files

The transmitter stores profiles in SPIFFS as `profile1.json`, `profile2.json` and so on. Each file can be up to **8,192 bytes**.

### ESP-NOW example

A minimal `profile1.json` for ESP-NOW on channel 3 looks like this.

```json
{
  "transmitter_mode": "ESPNOW",
  "espnow_channel": 3,
  "espnow_key": 0,
  "espnow_long_range_mode": false,
  "ap_name": "hxrct",
  "ap_password": ""
}
```

Browse the full example sets for the [external transmitter module](../examples/tx_external_module/data/) and the [DIY controller](../examples/tx_diy_controller/data/).

## Handling errors

You can check the error log and fix a profile from your phone. The transmitter enters [configuration mode](mode_configuration.md) automatically if the selected profile is missing or unreadable. To enter it manually, select **profile 10**.

Connect your phone to the transmitter’s Wi-Fi network (default **hxrct**) and open [192.168.4.1](http://192.168.4.1/). Stay connected if your phone warns that the network has no internet access.

### Find the problem

| 1. Open **System** | 2. Open **Profiles** |
| --- | --- |
| Under **Error log**, check the last entry. In this example, the transmitter could not parse `profile1.json`. | Tap **1 · Not readable**. The web interface opens the text editor and highlights the error below it. |
| [<img src="tx-system.png" width="300" alt="System tab showing the error Unable to parse /profile1.json">](tx-system.png) | [<img src="tx-profiles.png" width="300" alt="Profiles tab showing profile 1 marked Not readable">](tx-profiles.png) |

### Fix the profile

| 3. Correct the JSON | 4. Check the settings |
| --- | --- |
| Here, a comma is missing after `"ESPNOW"` on line 2. Add the comma, wait for the error message to disappear, then tap **Save**. | The profile form opens. Check **Mode** and the link settings. If you change anything, tap **Save**. |
| [<img src="tx-profile-error.png" width="300" alt="Profile 1 text editor showing the missing comma and the JSON error above Save">](tx-profile-error.png) | [<img src="tx-profile-form.png" width="300" alt="Corrected profile 1 showing ESP-NOW mode and Wi-Fi channel 3">](tx-profile-form.png) |

**Select the profile again on your transmitter** to apply the changes.

If the profile shows **Empty**, tap it to create a profile. If it shows **Mode is not known**, open it and choose a [supported mode](#modes) from the **Mode** menu. Tap **Save**, then select the profile again.
