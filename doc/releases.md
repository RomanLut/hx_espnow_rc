# Releases

## Versions

All transmitters and receivers have the same version, `MAJOR.MINOR.PATCH`:

- MAJOR - transmitter and receiver have to be updated together, or old profiles do not work.
- MINOR - new features.
- PATCH - fixes only.

Version is defined in [HX_ESPNOW_RC_Version.h](../lib/hx_espnow_rc/HX_ESPNOW_RC_Version.h) and nowhere else. The firmware shows it in the log, on the settings page of configuration mode, and in CRSF device info.

| Shown | Meaning |
|---|---|
| `1.2.0` | release |
| `1.2.0-rc1` | release candidate |
| `1.2.0-dev-gabc1234` | commit abc1234, before release 1.2.0 |
| `1.2.0-5-gabc1234` | commit abc1234, 5 commits after release 1.2.0 |
| `...-dirty` | sources were changed after the commit |
| `1.2.0-source` | built from downloaded sources, without git |

If HXRC_PROTOCOL_VERSION or the protocol of BLE MAVLink is changed, old and new firmware do not connect: it is a new MAJOR version.

`main` can be released at any time. New features are made in branches.

Versions of PlatformIO platforms and libraries are exact in `platformio.ini`, so the same sources give the same firmware. Update them in a separate commit and test the devices again.

## Automatic builds

Each push builds all devices from [devices.json](../tools/devices.json). Download them in GitHub: Actions, the run, artifact `firmware`. Add a new project to `devices.json` to have it in builds, releases and on the flashing page.

### Receiver settings sector

The browser installer adds a 4 KB flash image only when the user chooses **Set channel and key**. Firmware-only manifests omit it. The packager reads the sector address from the built firmware and checks that no firmware image overlaps it.

| Receiver | Reserved sector | Offset |
| --- | --- | --- |
| ESP-01, 1 MB | Arduino EEPROM | `0xfb000` |
| D1 mini, 4 MB | Arduino EEPROM | `0x3fb000` |
| ESP32, ESP32-CAM, ESP32-S3 | `hxrc` data partition | `0x3ef000` |

Keep these sectors free of other data. The [installer](../tools/web/receiver.js) writes a 12-byte record with the magic `HXRC`, version 1, channel, little-endian 16-bit key and little-endian CRC-32 of the first eight bytes. The [receiver](../lib/hx_espnow_rc/HX_ESPNOW_RC_ReceiverSettings.h) checks the record at startup. If the record is missing or invalid, the receiver uses its compiled defaults.

## Site

https://romanlut.github.io/hx_espnow_rc/ is the landing page, `install.html` flashes the devices. Pages are in [tools/web](../tools/web).

The site is updated by the Pages workflow when:

- a release is published: firmware of this release,
- pages are changed on `main`: the same firmware with new pages,
- before the first release, each build of `main`: its firmware, marked as a development build.

Required once, in settings of the repository:

- Pages: Source: GitHub Actions.
- Environments: github-pages: Deployment branches and tags: `main`, and tag rule `v*`.

## How to make a release

1. Merge everything to `main`. Update [CHANGELOG.md](../CHANGELOG.md): what is new, what is fixed, what to do when updating, what was not tested.
2. Set `HXRC_VERSION` to `1.2.0-rc1`, commit, push. Create and push tag `v1.2.0-rc1`.
3. GitHub builds the firmware and creates a draft of the release. Publish it, it is marked as a pre-release.
4. Actions, Pages, Run workflow, tag `v1.2.0-rc1`: the page flashes the release candidate now, and says so.
5. Test these files, see below. If something is changed, repeat with `rc2`.
6. Set `HXRC_VERSION` to `1.2.0` and the date in CHANGELOG.md. Do not change anything else. Commit, push, tag `v1.2.0`.
7. Check the draft and publish it. The flashing page is updated automatically.

## Tests before a release

- [ ] All builds and PC tests in GitHub have passed.
- [ ] Transmitter is updated from the page: version is new, profiles are kept.
- [ ] New board is flashed from the page with example profiles: configuration mode opens in a phone, a profile is edited and saved.
- [ ] Flash an ESP8266 and an ESP32 receiver with a custom channel and key. Verify the matching transmitter connects and a different key does not.
- [ ] Update both receivers with **Keep settings** and no erase. Power cycle and verify the custom link still works.
- [ ] ESP-NOW: channels, telemetry, failsafe when the transmitter is off, connection again when it is on.
- [ ] ELRS: channels, telemetry, failsafe when the transmitter is off, connection again when it is on, 30 minutes without lost connection.
- [ ] External module: SBUS, and CRSF at 115200, 400000, 921600 and 1870000. Sensors are shown in RC controller.
- [ ] The previous version of a receiver works with the new transmitter, if MAJOR is the same.
