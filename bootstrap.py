"""Fetch the pinned development kit without touching attached hardware."""
import argparse
import hashlib
from pathlib import Path
import tempfile
from urllib.request import urlopen


RELEASES = {
    "flippercast": "v0.1.0-dev.3",
    "flippercast-receiver": "v0.1.0-dev.4",
}


def fetch(name, digest, directory):
    repo = "flippercast-receiver" if name.endswith(".apk") else "flippercast"
    url = f"https://github.com/gl0wa/{repo}/releases/download/{RELEASES[repo]}/{name}"
    checksum = hashlib.sha256()
    remaining = 64 * 1024 * 1024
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


def main():
    lock = Path(__file__).with_name("downloads.sha256")
    hashes = {name: sha for sha, name in (line.split() for line in lock.read_text().splitlines())}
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
        for name in (f"esp-{args.board}.zip", f"flipper-f7-{args.firmware}.zip", "flippercast-tv-debug.apk"):
            fetch(name, hashes[name], stage)
        stage.rename(args.output)


if __name__ == "__main__":
    main()
