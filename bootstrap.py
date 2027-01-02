"""Fetch the pinned Chromecast development kit without touching attached hardware."""
import argparse
import hashlib
import re
from pathlib import Path
import tempfile
from urllib.request import urlopen


MAX_DOWNLOAD = 64 * 1024 * 1024
RELEASE = "v0.1.0-dev.8"
ASSET = re.compile(r"(?:esp-[a-z0-9-]+|flipper-f7-(?:stock|mntm-011))[.]zip")


def fetch(name, digest, directory):
    if not ASSET.fullmatch(name):
        raise ValueError(f"Invalid release asset: {name}")
    url = f"https://github.com/gl0wa/flippercast/releases/download/{RELEASE}/{name}"
    checksum = hashlib.sha256()
    remaining = MAX_DOWNLOAD
    with urlopen(url, timeout=60) as response, (directory / name).open("xb") as target:
        while chunk := response.read(65536):
            remaining -= len(chunk)
            if remaining < 0:
                raise ValueError(f"Oversized download: {name}")
            checksum.update(chunk)
            target.write(chunk)
    if checksum.hexdigest() != digest:
        raise ValueError(f"Checksum mismatch: {name}")
    print("Verified", name)


def read_lock(lock):
    hashes = {}
    for number, line in enumerate(lock.read_text(encoding="ascii").splitlines(), 1):
        digest, _, name = line.partition("  ")
        if not re.fullmatch(r"[0-9a-f]{64}", digest) or not ASSET.fullmatch(name) or name in hashes:
            raise ValueError(f"Invalid or duplicate release asset on line {number}")
        hashes[name] = digest
    return hashes


def main():
    hashes = read_lock(Path(__file__).with_name("downloads.sha256"))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--board", choices=[n[4:-4] for n in hashes if n.startswith("esp-")], default="flipper-s2")
    parser.add_argument("--firmware", choices=["stock", "mntm-011"], default="stock")
    parser.add_argument("--output", type=Path, default=Path("flippercast-kit"))
    args = parser.parse_args()
    if args.output.exists():
        parser.error("Choose a new output directory")
    with tempfile.TemporaryDirectory(dir=args.output.parent) as tmp:
        stage = Path(tmp) / "kit"
        stage.mkdir()
        names = [f"esp-{args.board}.zip", f"flipper-f7-{args.firmware}.zip"]
        for name in names:
            fetch(name, hashes[name], stage)
        stage.rename(args.output)


if __name__ == "__main__":
    main()
