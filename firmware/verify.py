# SPDX-License-Identifier: GPL-3.0-or-later
"""Run inside the pinned upstream tree with PYTHONPATH=scripts."""
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import zlib

from flipper.assets.coprobin import CoproBinary
from flipper.assets.obdata import ObReferenceValuesGenerator, OptionByte


def require(condition, reason):
    if not condition:
        raise SystemExit(reason)


bundle = Path(sys.argv[1])
fields = dict(
    line.split(": ", 1)
    for line in (bundle / "update.fuf").read_text().splitlines()
    if not line.startswith("#")
)
for field, expected in {
    "Target": "7",
    "Radio": "radio.bin",
    "Radio version": "01 14 00 00 02 01",
    "Radio address": "00 E0 0C 08",
    "Loader": "updater.bin",
    "Firmware": "firmware.dfu",
    "Resources": "resources.ths",
    "Splashscreen": "splash.bin",
}.items():
    require(fields[field] == expected, f"Unexpected {field}")
for name in ["Radio", "Loader", "Firmware", "Resources", "Splashscreen"]:
    payload = (bundle / fields[name]).read_bytes()
    require(payload, f"Empty {name}")
    if name in ("Radio", "Loader"):
        crc = int.from_bytes(bytes.fromhex(fields[name + " CRC"]), "little")
        require(crc == zlib.crc32(payload), f"Invalid {name} CRC")
require((bundle / "updater.bin").stat().st_size <= 128 * 1024, "Oversized updater")

radio = bundle / "radio.bin"
require(
    hashlib.sha256(radio.read_bytes()).hexdigest()
    == "1145b7d2a7d21df6f33ddb62c6a6535f8d13a7390e307ae31ba9eeecda3c0834",
    "Unexpected ST radio payload",
)
image = CoproBinary(radio)
footer = image.img_sig
boundary = image.get_flash_load_addr()
require(boundary == 0x080CE000 and footer.flash_4ks == 38, "Unexpected Full layout")

# Reconstruct the reference from pristine stock and the pinned image.
# Only the four CPU2-managed, read-only offsets may differ.
offset = boundary - 0x08000000
expected_ob = {
    "SFSA": offset // 4096,
    "SBRV": offset // 4,
    "SBRSA": footer.sram2a_1ks,
    "SNBRSA": footer.sram2b_1ks,
}
generator = ObReferenceValuesGenerator()
original = subprocess.check_output(["git", "show", "HEAD:scripts/ob.data"], text=True)
for line in original.splitlines():
    option = OptionByte(line)
    if option.name in expected_ob:
        require(option.mode == OptionByte.OBMode.READ, "Writable secure boundary")
        option.value = expected_ob.pop(option.name)
    generator.apply(option)
require(not expected_ob, "Missing secure boundary")
ob = generator.export()
for field, expected in [
    ("OB reference", ob.reference),
    ("OB mask", ob.compare_mask),
    ("OB write mask", ob.write_mask),
]:
    require(bytes.fromhex(fields[field]) == expected, f"Unexpected {field}")

# Require one standard DfuSe target and a single contiguous CPU1 image.
dfu = (bundle / "firmware.dfu").read_bytes()
firmware = Path("build/f7-firmware-C/firmware.bin").read_bytes()
require(dfu[:6] == b"DfuSe\x01" and dfu[10] == 1, "Invalid DfuSe header")
require(struct.unpack_from("<III", dfu, 281) == (1, 0x08000000, len(firmware)), "Invalid DFU layout")
require(dfu[293:-16] == firmware and b"fc_scan" in firmware, "Missing diagnostic image")
require(zlib.crc32(dfu) == 0xFFFFFFFF, "Bad DfuSe CRC")
pages = (len(firmware) + 4095) // 4096
free = offset // 4096 - pages
require(free > 0, "No free pages before Full stack")
print(f"CPU1 {len(firmware)} bytes, {pages} pages. {free} full pages before {boundary:#010x}.")
print(f"ST 1.20.0 Full footer: {footer.get_details()}")
