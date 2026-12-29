"""Build and flash the JR module (examples/tx_external_module) without the BOOT button.

The ESP32 board inside the module has no capacitor on EN. The usual reset sequence of esptool
and PlatformIO starts the firmware instead of the bootloader ("Wrong boot mode detected (0x13)").
A very short EN pulse while IO0 is low enters download mode in about 1 of 10 attempts,
so it is repeated until ROM reports download mode.

Only bootloader, partition table and firmware are written. Profiles in SPIFFS are not changed.

Run with Python of PlatformIO:
  ~/.platformio/penv/Scripts/python.exe tools/flash_jr_module.py --port COM14
"""
import argparse
import os
import subprocess
import sys
import time

import serial

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PROJECT = os.path.join(ROOT, "examples", "tx_external_module")
BUILD = os.path.join(PROJECT, ".pio", "build", "esp32doit-devkit-v1")
CORE = os.environ.get("PLATFORMIO_CORE_DIR") or os.path.join(os.path.expanduser("~"), ".platformio")

ENTER_TIMEOUT_S = 60
MARKER = b"waiting for download"


def enter_download_mode(port):
    """DTR => IO0 low, RTS => EN low, both together => none of them."""
    start = time.time()
    attempts = 0
    while time.time() - start < ENTER_TIMEOUT_S:
        attempts += 1
        port.dtr = True
        port.rts = False
        time.sleep(0.05)
        port.reset_input_buffer()
        # Do not add delays here: the pulse has to be as short as possible.
        port.rts = True
        port.dtr = False
        port.dtr = True
        port.rts = False
        time.sleep(0.05)
        port.dtr = False
        text = b""
        end = time.time() + 0.25
        while time.time() < end and MARKER not in text:
            text += port.read(port.in_waiting or 1)
        if MARKER in text:
            print("\nDownload mode after %d attempts, %.0f s" % (attempts, time.time() - start), flush=True)
            port.reset_input_buffer()
            return
    print("\nNo download mode after %d attempts" % attempts, flush=True)


def check_boot(name):
    """One reset, no panic. Release firmware does not print anything after the ROM messages."""
    port = serial.Serial()
    port.port, port.baudrate, port.timeout = name, 115200, 0.1
    port.dtr = port.rts = False
    port.open()
    port.rts = True
    time.sleep(0.1)
    port.rts = False
    text = b""
    end = time.time() + 6
    while time.time() < end:
        text += port.read(4096)
    port.close()
    boots = text.count(b"rst:0x")
    ok = boots == 1 and b"SPI_FAST_FLASH_BOOT" in text and b"Guru" not in text and b"Backtrace" not in text
    print("Boot check: %s (%d boots in 6 s)" % ("OK" if ok else "FAILED", boots))
    if not ok:
        print(text[-1500:].decode("ascii", "replace"))
    return ok


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", required=True)
    parser.add_argument("--no-build", action="store_true", help="flash the existing build")
    args = parser.parse_args()

    if not args.no_build:
        subprocess.run([sys.executable, "-m", "platformio", "run", "-s", "-d", PROJECT], check=True)

    sys.path.insert(0, os.path.join(CORE, "packages", "tool-esptoolpy"))
    import esptool
    from esptool.reset import ClassicReset

    ClassicReset.reset = lambda self: enter_download_mode(self.port)
    files = []
    for address, name in (("0x1000", "bootloader.bin"), ("0x8000", "partitions.bin"), ("0x10000", "firmware.bin")):
        files += [address, os.path.join(BUILD, name)]
    esptool.main(["--chip", "esp32", "--port", args.port, "--baud", "460800", "--connect-attempts", "2",
                  "write_flash", "-z", "--flash_mode", "dio", "--flash_freq", "40m", "--flash_size", "4MB"] + files)
    return 0 if check_boot(args.port) else 1


if __name__ == "__main__":
    sys.exit(main())
