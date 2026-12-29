# Agent Instructions

## ESP32 PlatformIO serialization

- Never run PlatformIO build, clean, or upload operations concurrently. They share packages, build outputs, and serial ports.
- Use `C:\Users\roman\.platformio\penv\Scripts\pio.exe`; do not use a global `pio` command.
- Before retrying a failed or timed-out operation, confirm that its PlatformIO, Python, SCons, esptool, CMake, Ninja, and compiler child processes have exited. Never overlap a retry with the original operation.
- Do not clean unless generated state is demonstrably invalid. Prefer an incremental build.

## ESP32-S3 MAVLink USB receiver flashing

For `examples/rx_esp32s3_mavlink_rc_usb`, use the project skill at
`.codex/skills/flash-esp32s3/SKILL.md`. It is the single source of truth for
building, bootloader entry, COM-port rediscovery, flashing, recovery, and
post-flash USB/MAVLink verification.

## JR module flashing (`examples/tx_external_module`)

The BOOT button is inside the shell and is not accessible. Never ask the user to press it.
Do not use `pio run -t upload`: the board has no capacitor on EN, so the usual reset
sequence starts the firmware ("Wrong boot mode detected (0x13)"). It works only by luck.

Build, flash and check the boot with one command, using Python of PlatformIO:

`~/.platformio/penv/Scripts/python.exe tools/flash_jr_module.py --port COM14`

- Find the port first with `pio device list`. The module is a CP210x, `10C4:EA60`. The DIY controller
  can look the same: if it is not clear which one is connected, check before flashing.
- The script repeats a very short EN pulse until the board enters download mode, up to 60 seconds.
  If it gives up, run it again with `--no-build`.
- It writes only the firmware. Do not upload the filesystem image unless the user asks:
  it replaces the profiles and the binding phrase stored on the module.
