#!/usr/bin/env python3
"""Package, verify or install a FlipperCast Arduino ESP32 build."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import sys
from typing import NamedTuple

ROOT = Path(__file__).resolve().parents[1]
ESPTOOL = "5.1.0"


class Target(NamedTuple):
    chip: str
    chip_id: int
    mb: int

    @property
    def boot(self):
        return 0x1000 if self.chip in ("ESP32", "ESP32-S2") else 0


TARGETS = {
    "flipper-s2": Target("ESP32-S2", 2, 4),
    "wroom": Target("ESP32", 0, 4),
    "s3-n8": Target("ESP32-S3", 9, 8),
    "s3-n16r8": Target("ESP32-S3", 9, 16),
    "atoms3": Target("ESP32-S3", 9, 8),
    "atoms3-lite": Target("ESP32-S3", 9, 8),
    "xiao-c3": Target("ESP32-C3", 5, 4),
    "xiao-s3": Target("ESP32-S3", 9, 8),
    "supermini-c3": Target("ESP32-C3", 5, 4),
}

# Arduino-ESP32 2.0.17 huge_app.csv and OTA initializer. Review any change
# together with the erase boundaries and the project's partition selection.
FIXED = {
    "partitions.bin": "aaae2888c5a6a348004b5b436f47abb25ae32e72d9003902955a998eda723edd",
    "boot_app0.bin": "f94c5d786a7a8fab06ac5d10e33bf37711a6697636dc037559ea19cc410a17f0",
}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def read(path, limit):
    if path.is_symlink() or not path.is_file():
        raise ValueError(f"Expected regular file {path}")
    with path.open("rb") as f:
        data = f.read(limit + 1)
    if not 0 < len(data) <= limit:
        raise ValueError(f"Invalid size for {path.name} (limit {limit} bytes)")
    return data


def validate(name, data, target):
    if name in FIXED:
        if digest(data) != FIXED[name]:
            raise ValueError(f"Unexpected {name} for huge_app")
        return
    # Espressif extended image header, app descriptor and appended SHA-256.
    if (len(data) < 80 or data[0] != 0xE9 or data[23] != 1
            or int.from_bytes(data[12:14], "little") != target.chip_id
            or 1 << (data[3] >> 4) != target.mb
            or (data[32:36] == bytes.fromhex("3254cdab")) != (name == "firmware.bin")
            or hashlib.sha256(data[:-32]).digest() != data[-32:]):
        raise ValueError(f"Invalid {name} for {target.chip} {target.mb}MB")


def bundle(profile, directory, *, build=False):
    target = TARGETS[profile]
    layout = [
        ("bootloader.bin", target.boot, 0x8000 - target.boot),
        ("partitions.bin", 0x8000, 0x1000),
        ("boot_app0.bin", 0xE000, 0x2000),
        ("firmware.bin", 0x10000, 0x300000),
    ]
    images = []
    files = []
    for name, offset, limit in layout:
        path = directory / name
        if build and name == "boot_app0.bin":
            core = Path(os.environ.get("PLATFORMIO_CORE_DIR", "~/.platformio")).expanduser()
            path = core / "packages/framework-arduinoespressif32/tools/partitions" / name
        data = read(path, limit)
        validate(name, data, target)
        images.append((offset, data))
        files.append(dict(name=name, offset=hex(offset), size=len(data), sha256=digest(data)))
    meta = dict(format=1, profile=profile, chip=target.chip, flashMB=target.mb, files=files)
    manifest = (json.dumps(meta, indent=2, sort_keys=True) + "\n").encode()
    return manifest, images


def pack(profile, dest):
    manifest, images = bundle(profile, ROOT / "esp/.pio/build" / profile, build=True)
    dest.mkdir(parents=True, exist_ok=False)
    for entry, (_, data) in zip(json.loads(manifest)["files"], images):
        (dest / entry["name"]).write_bytes(data)
    (dest / "manifest.json").write_bytes(manifest)
    print(f"{profile} manifest.json SHA-256 {digest(manifest)}")


def check(profile, directory, expected):
    manifest = read(directory / "manifest.json", 4096)
    if digest(manifest) != expected.lower():
        raise ValueError("Manifest SHA-256 differs from trusted build")
    # Reconstruct the entire manifest. No artifact-specified paths, shell
    # commands or offsets are ever used. Flash this same snapshot from RAM.
    canonical, images = bundle(profile, directory)
    if canonical != manifest:
        raise ValueError("Profile, layout or image hashes differ from manifest")
    print(f"Verified {profile} manifest and four images")
    for offset, data in images:
        print(f"  0x{offset:05x}  {len(data):7d} bytes  {digest(data)}")
    return images


def install(tool, ports, profile, port, images):
    target = TARGETS[profile]
    if "://" in port or not port.isprintable() or ports.count(port) != 1:
        raise ValueError("Supply one exact, currently listed local serial port")
    with tool.detect_chip(port=port, baud=115200) as rom:
        if rom.CHIP_NAME != target.chip or rom.IMAGE_CHIP_ID != target.chip_id:
            raise ValueError(f"Detected {rom.CHIP_NAME}, expected {target.chip}")
        if (rom.secure_download_mode or rom.get_secure_boot_enabled()
                or rom.get_flash_encryption_enabled()):
            raise ValueError("Protected device, refusing installation")
        esp = tool.run_stub(rom)
        tool.attach_flash(esp)
        size = tool.detect_flash_size(esp)
        if size != f"{target.mb}MB":
            raise ValueError(f"Detected flash {size}, expected {target.mb}MB")
        print(f"Detected {rom.CHIP_NAME}, {size}. Check PCB, antenna and PSRAM markings.")
        print("Replaces bootloader, partitions, OTA selection and app. Data may be lost.")
        phrase = f"FLASH {profile} {port}"
        if input(f"Type {phrase} to proceed: ") != phrase:
            raise ValueError("Confirmation failed, no flash written")
        tool.write_flash(esp, images)
        tool.verify_flash(esp, images)
        tool.reset_chip(esp)
    print("Flash verified. Release BOOT and tap RESET if needed.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    for action in ("pack", "check", "flash"):
        sub = actions.add_parser(action)
        sub.add_argument("profile", choices=TARGETS)
        sub.add_argument("directory", type=Path)
        if action != "pack":
            sub.add_argument("--sha256", required=True, help="trusted manifest.json SHA-256")
        if action == "flash":
            sub.add_argument("--port", required=True, help="exact local serial port")
    args = parser.parse_args()
    if args.action == "pack":
        pack(args.profile, args.directory)
        return
    images = check(args.profile, args.directory, args.sha256)
    if args.action == "flash":
        try:
            import esptool
            from serial.tools.list_ports import comports
        except ImportError as exc:
            raise ValueError("Install installer/requirements.txt first") from exc
        if esptool.__version__ != ESPTOOL:
            raise ValueError(f"Requires esptool {ESPTOOL}")
        try:
            install(esptool, [p.device for p in comports()], args.profile, args.port, images)
        except esptool.FatalError as exc:
            raise ValueError(str(exc)) from exc


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, EOFError, KeyboardInterrupt) as exc:
        sys.exit(f"Stopped: {exc or 'cancelled'}. See docs/hardware.md for recovery.")
