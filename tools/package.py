#!/usr/bin/env python3
"""Collects built firmware for a release. Used by /.github/workflows/build.yml, works on PC too.

package.py list                         devices, JSON
package.py device ID PARTS              copy files of one built example to PARTS/ID
package.py site PARTS SITE              site with the page for flashing from the browser
package.py pages SITE                   pages of an existing site again, from tools/web
package.py release PARTS SITE OUT       files for the release
package.py notes                        text of the release, from CHANGELOG.md
package.py check TAG                    fails if the tag is not the version in the sources
"""
import base64
import hashlib
import html
import io
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parent.parent
DEVICES = json.loads((ROOT / "tools/devices.json").read_text(encoding="utf-8"))
DOC_URL = "https://github.com/RomanLut/hx_espnow_rc/blob/main/doc/"

# https://github.com/esphome/esp-web-tools, Apache-2.0
WEB_TOOLS_URL = "https://registry.npmjs.org/esp-web-tools/-/esp-web-tools-10.5.2.tgz"
WEB_TOOLS_SHA512 = "i5qsHv1bnrb/9gmKEN7qIaDTMOMy6OctrgFVXStrU2s79erY2Z7IKydveNk0eDhQTarfwyR4eXspOUIF6kYawg=="

BOOTLOADER_OFFSET = {"ESP32": 0x1000, "ESP32-S3": 0}
SECTOR_SIZE = 4096


def source_version():
    text = (ROOT / "lib/hx_espnow_rc/HX_ESPNOW_RC_Version.h").read_text(encoding="utf-8")
    return re.search(r'#define HXRC_VERSION "([^"]+)"', text).group(1)


def firmware_version(path):
    """Version with commit, as it is shown by the firmware."""
    found = re.findall(rb"(?<![\w.-])" + re.escape(source_version().encode()) + rb"[-\w]*(?=\0)", path.read_bytes())
    if not found:
        sys.exit(f"{path}: version is not found")
    return max(found, key=len).decode()


def partitions(path):
    data = path.read_bytes()
    result = {}
    for i in range(0, len(data), 32):
        if data[i:i + 2] != b"\xaa\x50":
            break
        offset, size = struct.unpack("<II", data[i + 4:i + 12])
        result[data[i + 12:i + 28].rstrip(b"\0").decode()] = (offset, size)
    return result


def core_dir():
    return Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio"))


def boot_app0():
    core = core_dir()
    found = {p.read_bytes() for p in core.glob("packages/framework-arduinoespressif32*/tools/partitions/boot_app0.bin")}
    if len(found) != 1:
        sys.exit(f"{core}: {len(found)} different boot_app0.bin")
    return found.pop()


def eeprom_offset(build):
    """Use the address the ESP8266 linker assigned to Arduino EEPROM."""
    nm = core_dir() / "packages/toolchain-xtensa/bin/xtensa-lx106-elf-nm"
    if os.name == "nt":
        nm = nm.with_suffix(".exe")
    symbols = subprocess.check_output([nm, build / "firmware.elf"], text=True)
    match = re.search(r"^([0-9a-fA-F]+) A _EEPROM_start$", symbols, re.M)
    if not match:
        sys.exit(f"{build}: missing EEPROM sector")
    return int(match.group(1), 16) - 0x40200000


def receiver_offset(device, build, table, images, out):
    """Only advertise a settings sector if it is reserved and separate from every image."""
    if device["chip"] == "ESP8266":
        offset = eeprom_offset(build)
        # EEPROM is followed by four SDK sectors (RF calibration and Wi-Fi).
        flash_size = {"esp01_1m": 0x100000, "d1_mini": 0x400000}[device["env"]]
        if offset != flash_size - 5 * SECTOR_SIZE:
            sys.exit(f"{build}: unexpected EEPROM address {offset:#x}")
    else:
        offset, size = table.get("hxrc", (0, 0))
        if size != SECTOR_SIZE or offset != 0x3ef000:
            sys.exit(f"{build}: missing or invalid hxrc partition")
        for label, (start, length) in table.items():
            if label != "hxrc" and start < offset + size and start + length > offset:
                sys.exit(f"{build}: hxrc overlaps {label}")
    if offset % SECTOR_SIZE or any(start + (out / name).stat().st_size > offset for name, start in images):
        sys.exit(f"{build}: unsafe settings offset {offset:#x}")
    return offset


def copy_device(device_id, parts):
    device = next(d for d in DEVICES if d["id"] == device_id)
    build = ROOT / "examples" / device_id / ".pio/build" / device["env"]
    out = parts / device_id
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    shutil.copy(build / "firmware.bin", out)
    images = [("firmware.bin", 0)]
    table = {}
    if device["chip"] != "ESP8266":
        table = partitions(build / "partitions.bin")
        shutil.copy(build / "bootloader.bin", out)
        shutil.copy(build / "partitions.bin", out)
        (out / "boot_app0.bin").write_bytes(boot_app0())
        images = [("bootloader.bin", BOOTLOADER_OFFSET[device["chip"]]), ("partitions.bin", 0x8000),
                  ("boot_app0.bin", table["otadata"][0]), ("firmware.bin", table["app0"][0])]
        if (out / "firmware.bin").stat().st_size > table["app0"][1]:
            sys.exit(f"{device_id}: firmware is too big")
        if device.get("files"):
            shutil.copy(build / "spiffs.bin", out)
            if (out / "spiffs.bin").stat().st_size != table["spiffs"][1]:
                sys.exit(f"{device_id}: wrong size of the filesystem")
            images.append(("spiffs.bin", table["spiffs"][0]))
    info = {**device, "version": firmware_version(out / "firmware.bin"),
            "images": [{"path": name, "offset": offset} for name, offset in images]}
    if device["type"] == "Receivers":
        info["receiverConfig"] = {"version": 1, "offset": receiver_offset(device, build, table, images, out)}
    (out / "info.json").write_text(json.dumps(info, indent=1))
    print(device_id, info["version"])


def load_parts(parts):
    result = [json.loads((parts / d["id"] / "info.json").read_text()) for d in DEVICES]
    versions = {d["version"] for d in result}
    if len(versions) != 1:
        sys.exit(f"different versions: {versions}")
    return result, versions.pop()


def web_tools(out):
    with urllib.request.urlopen(WEB_TOOLS_URL, timeout=60) as response:
        data = response.read()
    if base64.b64encode(hashlib.sha512(data).digest()).decode() != WEB_TOOLS_SHA512:
        sys.exit("esp-web-tools: wrong checksum")
    out.mkdir()
    with tarfile.open(fileobj=io.BytesIO(data)) as tar:
        for member in tar.getmembers():
            name = Path(member.name)
            if member.isfile() and (name.parent.as_posix() == "package/dist/web" or member.name == "package/LICENSE"):
                (out / name.name).write_bytes(tar.extractfile(member).read())


def manifest(device, images):
    result = {
        "name": f"{device['name']} ({device['board']})",
        "version": device["version"],
        "new_install_prompt_erase": True,    # without it all data is erased
        "new_install_improv_wait_time": 0,
        "builds": [{"chipFamily": device["chip"], "parts": images}],
    }
    if "receiverConfig" in device:
        result["receiverConfig"] = device["receiverConfig"]
    return json.dumps(result, indent=1)


def make_site(parts, site):
    """Firmware of PARTS, with the pages of tools/web."""
    devices, version = load_parts(parts)
    shutil.rmtree(site, ignore_errors=True)
    site.mkdir(parents=True)
    web_tools(site / "esp-web-tools")
    for device in devices:
        out = site / "firmware" / device["id"]
        out.mkdir(parents=True)
        images = device["images"]
        for image in images:
            shutil.copy(parts / device["id"] / image["path"], out)
        (out / "manifest.json").write_text(manifest(device, [i for i in images if i["path"] != "spiffs.bin"]))
        if device.get("files"):
            (out / "manifest-files.json").write_text(manifest(device, images))
        (out / "info.json").write_text(json.dumps(device, indent=1))
    render_pages(site)


def render_pages(site):
    """Pages of tools/web for the firmware which is in SITE/firmware. Used again when only the pages are changed."""
    devices = [json.loads((site / "firmware" / d["id"] / "info.json").read_text())
               for d in DEVICES if (site / "firmware" / d["id"] / "info.json").exists()]
    if not devices:
        sys.exit(f"{site}: no firmware")
    version = devices[0]["version"]
    options = {}
    for device in devices:
        attributes = f'value="{device["id"]}" data-type="{device["type"]}"'
        if device.get("doc"):
            attributes += f' data-doc="{DOC_URL}{device["doc"]}"'
        if device.get("files"):
            attributes += ' data-files="1"'
        if device.get("receiverConfig", {}).get("version") == 1:
            attributes += f' data-receiver-config="{device["receiverConfig"]["offset"]}"'
        if device["chip"] == "ESP8266":
            attributes += ' data-esp8266="1"'
        if device["board"].startswith("ESP-01"):
            attributes += ' data-esp01="1"'
        if device["id"].endswith("_pwm"):
            attributes += ' data-pwm="1"'
        options.setdefault(device["type"], []).append(
            f'<option {attributes}>{html.escape(device["board"])} - {html.escape(device["name"])}</option>')
    groups = "\n".join(f'<optgroup label="{t}">\n' + "\n".join(o) + "\n</optgroup>" for t, o in options.items())
    for name in ("index.html", "install.html"):
        page = (ROOT / "tools/web" / name).read_text(encoding="utf-8")
        page = page.replace("{{VERSION}}", html.escape(version)).replace("{{DEVICES}}", groups)
        (site / name).write_text(page, encoding="utf-8")
    for name in ("aker.css", "site.js", "receiver.js"):
        shutil.copy(ROOT / "tools/web" / name, site)
    # Older release archives include the previous landing page video.
    (site / "hero.mp4").unlink(missing_ok=True)
    (site / "flight").mkdir(exist_ok=True)
    for path in (ROOT / "tools/web/flight").glob("*.js"):
        shutil.copy(path, site / "flight")
    (site / "version.txt").write_text(version + "\n")
    print("site", version)


def make_release(parts, site, out):
    devices, version = load_parts(parts)
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    for device in devices:
        folder = parts / device["id"]
        name = f"{device['id']}-{version}"
        shutil.copy(folder / "firmware.bin", out / f"{name}.bin")
        if device["chip"] != "ESP8266":
            image = bytearray()
            for item in device["images"]:
                image += b"\xff" * (item["offset"] - len(image)) + (folder / item["path"]).read_bytes()
            (out / f"{name}-full.bin").write_bytes(image)
    with zipfile.ZipFile(out / f"web-flasher-{version}.zip", "w", zipfile.ZIP_DEFLATED) as z:
        for path in sorted(site.rglob("*")):
            if path.is_file():
                z.write(path, path.relative_to(site).as_posix())
    sums = "".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in sorted(out.iterdir()))
    (out / "SHA256SUMS.txt").write_text(sums, newline="\n")
    print("release", version, len(list(out.iterdir())), "files")


def notes():
    version = source_version().split("-")[0]
    text = (ROOT / "CHANGELOG.md").read_text(encoding="utf-8").replace("\r\n", "\n")
    found = re.search(rf"^## v{re.escape(version)}\b[^\n]*\n(.*?)(?=^## v|\Z)", text, re.S | re.M)
    if not found or not found.group(1).strip():
        sys.exit(f"CHANGELOG.md has no text for v{version}")
    # links to files of the project do not work in the text of a release
    body = re.sub(r"\]\(/?(?!https?:)", f"](https://github.com/RomanLut/hx_espnow_rc/blob/v{source_version()}/", found.group(1).strip())
    return body + "\n\n" + (ROOT / "tools/web/release_files.md").read_text(encoding="utf-8")


def main():
    command, args = (sys.argv[1] if len(sys.argv) > 1 else ""), [Path(a) for a in sys.argv[2:]]
    if command == "list":
        print(json.dumps([{"id": d["id"], "env": d["env"], "files": bool(d.get("files"))} for d in DEVICES]))
    elif command == "device" and len(args) == 2:
        copy_device(sys.argv[2], args[1])
    elif command == "site" and len(args) == 2:
        make_site(*args)
    elif command == "pages" and len(args) == 1:
        render_pages(args[0])
    elif command == "release" and len(args) == 3:
        make_release(*args)
    elif command == "notes":
        sys.stdout.reconfigure(encoding="utf-8")
        print(notes())
    elif command == "check" and len(args) == 1:
        if sys.argv[2] != "v" + source_version():
            sys.exit(f"tag {sys.argv[2]}, but version in the sources is {source_version()}")
        notes()
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
