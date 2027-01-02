"""Audit the pinned Chromecast kit offline or fetch the exact files from public GitHub releases."""
import argparse
import hashlib
from pathlib import Path, PurePosixPath
import re
import stat
import struct
import tempfile
from zipfile import ZipFile

import bootstrap
from installer import flash

ROOT = Path(__file__).resolve().parent
FAP_BUILD = "6ebb6118f2c48110c407ab070f1db8a0e966fdad"
CORE_BUILD = "6ebb6118f2c48110c407ab070f1db8a0e966fdad"
APIS = {"stock": (88, 2), "mntm-011": (86, 0)}
BUNDLES = {f"esp-{p}.zip" for p in flash.TARGETS} | {f"flipper-f7-{f}.zip" for f in APIS}
FAPS = {"flippercast.fap": "FlipperCast", "show_on_tv.fap": "Show on TV"}


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def check_members(archive):
    seen = set()
    size = 0
    for entry in archive.infolist():
        path = PurePosixPath(entry.filename)
        require(not path.is_absolute() and ".." not in path.parts and "\\" not in entry.filename
                and str(path) == entry.filename.rstrip("/") and entry.filename not in seen
                and not stat.S_ISLNK(entry.external_attr >> 16), "Unsafe or duplicate ZIP entry")
        size += entry.file_size
        require(size <= bootstrap.MAX_DOWNLOAD and len(seen) < 4096, "Archive exceeds kit limits")
        seen.add(entry.filename)
    require(archive.testzip() is None, "Archive CRC failure")
    return seen


def check_fap(data, name, api):
    # ELF32 little-endian ARM, with a Flipper application manifest in .fapmeta.
    require(len(data) >= 52 and data[:6] == b"\x7fELF\1\1" and data[18:20] == b"\x28\0", "Expected an ARM FAP")
    offset, = struct.unpack_from("<I", data, 32)
    width, count, strings = struct.unpack_from("<HHH", data, 46)
    require(width == 40 and strings < count and offset + width * count <= len(data), "Bad ELF sections")

    def section(index):
        start, length = struct.unpack_from("<II", data, offset + width * index + 16)
        require(start + length <= len(data), "Truncated FAP section")
        return data[start:start + length]

    names = section(strings)
    matches = []
    for i in range(count):
        pos, = struct.unpack_from("<I", data, offset + width * i)
        if names.startswith(b".fapmeta\0", pos):
            matches.append(section(i))
    require(len(matches) == 1, "Missing or duplicate FAP manifest")
    meta = matches[0]
    require(meta.startswith(struct.pack("<4sIHHH", b"HDGR", 1, api[1], api[0], 7))
            and meta[20:52].split(b"\0")[0] == name.encode(), "FAP name, target or API mismatch")


def check_provenance(data, expected):
    first_line = data.decode("utf-8").partition("\n")[0]
    require(first_line == expected, "Source revision or target provenance mismatch")


def expected_members(name):
    """Lock each release archive to the files produced by its public build."""
    common = {"LICENSE", "README.md", "SHA256SUMS"}
    if name.startswith("flipper-f7-"):
        return common | set(FAPS) | {"SHA256-NOTICE.md", "provenance.txt"}
    expected = common | {
        "build.txt", "PROTOCOL.md", "manifest.json", "bootloader.bin", "partitions.bin",
        "boot_app0.bin", "firmware.bin", "LICENSE-AtomCast", "esp32-cast-LICENSE",
        "ArduinoJson-LICENSE.txt",
    }
    if name != "esp-flipper-s2.zip":
        expected.update({"NimBLE-Arduino-LICENSE", "NimBLE-Arduino-NOTICE",
                         "XboxControllerNotificationParser-LICENSE"})
    return expected


def check_bundle(path):
    name = path.name
    require(name in BUNDLES, f"Unsupported kit bundle: {name}")
    with ZipFile(path) as archive:
        members = check_members(archive)
        require(members == expected_members(name), "Unexpected or missing kit files")
        sums = {}
        for line in archive.read("SHA256SUMS").decode("ascii").splitlines():
            match = re.fullmatch(r"([0-9a-f]{64})  ([a-zA-Z0-9._-]+)", line)
            require(match and match[2] not in sums, "Bad internal checksums")
            sums[match[2]] = match[1]
        for file, digest in sums.items():
            require(hashlib.sha256(archive.read(file)).hexdigest() == digest, "Bad inner digest")
        if name.startswith("esp-"):
            require({"bootloader.bin", "partitions.bin", "boot_app0.bin", "firmware.bin", "manifest.json"} <= sums.keys(),
                    "Incomplete image checksums")
            profile = name[4:-4]
            check_provenance(archive.read("build.txt"), f"gl0wa/flippercast {CORE_BUILD} {profile}")
            with tempfile.TemporaryDirectory() as tmp:
                for file in ("bootloader.bin", "partitions.bin", "boot_app0.bin", "firmware.bin"):
                    (Path(tmp) / file).write_bytes(archive.read(file))
                manifest, _ = flash.bundle(profile, Path(tmp))
                require(manifest == archive.read("manifest.json"), "Wrong image or flash layout")
        else:
            require(FAPS.keys() <= sums.keys(), "Incomplete FAP checksums")
            firmware = name[len("flipper-f7-"):-4]
            api = APIS[firmware]
            check_provenance(archive.read("provenance.txt"),
                             f"FlipperCast {FAP_BUILD} for Flipper Zero f7 {firmware} API {api[0]}.{api[1]}")
            for file, label in FAPS.items():
                check_fap(archive.read(file), label, api)


def audit(directory, download=False):
    hashes = bootstrap.read_lock(ROOT / "downloads.sha256")
    require(set(hashes) == BUNDLES, "Pinned assets do not match supported profiles")
    for name, digest in hashes.items():
        path = directory / name
        if download:
            bootstrap.fetch(name, digest, directory)
        require(hashlib.sha256(flash.read(path, bootstrap.MAX_DOWNLOAD)).hexdigest() == digest,
                f"Bad release digest for {name}")
        check_bundle(path)
        print("Checked contents of", name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--offline", type=Path, help="directory with all locked artifacts")
    args = parser.parse_args()
    if args.offline:
        audit(args.offline)
    else:
        with tempfile.TemporaryDirectory() as temp:
            audit(Path(temp), download=True)
