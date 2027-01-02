"""Exercise the same C validator linked into the launcher, including exact bytes."""
import copy
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

base = {
    "schemaVersion": "1.0.0",
    "manifest": {
        "schemaVersion": "1.0.0",
        "id": "test.roll",
        "version": "1.0.0",
        "name": "Roll",
        "description": "Test roll",
        "author": "Example",
        "source": "https://example.org/roll",
        "license": "MIT",
        "category": "games",
        "artwork": {"glyph": "D", "color": "#A0BB00"},
        "entry": "main",
        "runtime": "^1.0.0",
        "sdk": "^1.0.0",
        "boards": ["any"],
        "modes": ["local", "hybrid"],
        "permissions": [],
    },
    "main": {"type": "action", "label": "Roll", "action": {"type": "roll", "sides": 6, "count": 1}},
}
raw = json.dumps(base).encode()
meta = {
    "schemaVersion": "1.0.0",
    "manifest": dict(reversed(list(base["manifest"].items()))),
    "path": "roll.fcp.json",
    "size": len(raw),
    "sha256": hashlib.sha256(raw).hexdigest(),
}

with tempfile.TemporaryDirectory() as tmp:
    package = Path(tmp) / "roll.fcp.json"
    release = Path(tmp) / "release.json"

    def check(data, expected, descriptor=None):
        package.write_bytes(data)
        args = [sys.argv[1], package]
        if descriptor:
            release.write_text(json.dumps(descriptor))
            args.append(release)
        result = subprocess.run(args)
        assert result.returncode == (0 if expected else 1), (data, descriptor, result.returncode)

    check(raw, True, meta)
    check(raw + b" ", False, meta)
    check(raw, False, dict(meta, path="../roll.fcp.json"))
    check(raw, False, dict(meta, manifest=dict(base["manifest"], name="Other")))
    check(raw, False, dict(meta, sha256="0" * 64))
    for bad in [raw[:-1], raw + b"{}", raw + b"\x00", raw.replace(b"Roll", b"\xff"),
                raw.replace(b'"sides": 6', b'"sides": 6, "sides": 7'),
                b'{"a":' + b"[" * 50 + b"]" * 50 + b"}",
                b'{"a":[' + b"0," * 200 + b"1]}"]:
        check(bad, False)
    for field, value in [
        ("id", "../evil"), ("name", 4), ("permissions", ["player.sd"]), ("sdk", "^2.0.0"),
        ("version", "01.0.0"), ("source", "https://a:b@example.org/roll"),
        ("modes", ["local", "local"]), ("script", "example.js"),
    ]:
        invalid = copy.deepcopy(base)
        invalid["manifest"][field] = value
        check(json.dumps(invalid).encode(), False)
    for view, perms in [
        ({"type": "controller", "players": 4}, ["controller.input"]),
        ({"type": "player"}, ["player.sd"]),
        ({"type": "signal", "bands": ["wifi", "subghz"]}, ["signal.subghz", "signal.wifi"]),
    ]:
        item = copy.deepcopy(base)
        item["main"] = view
        item["manifest"]["permissions"] = perms
        check(json.dumps(item).encode(), True)
        item["manifest"]["permissions"] = []
        check(json.dumps(item).encode(), False)

    workshop = dict(base, manifest=dict(base["manifest"], runtime="^1.1.0", sdk="^1.1.0"),
                    main={"type": "workshop", "activity": "led"})
    for slug in ("resistor", "led", "bits", "uart", "relay", "cargo", "orbit", "duel",
                 "morse", "antenna", "logic", "pixel", "display", "focus", "score", "lapse"):
        item = dict(workshop, main={"activity": slug, "type": "workshop"})
        data = json.dumps(item).encode()
        check(data, True, dict(meta, manifest=item["manifest"], size=len(data),
                               sha256=hashlib.sha256(data).hexdigest()))
    data = json.dumps(workshop).encode()
    check(data, True)
    check(data.replace(b'"activity": "led"', b'"activity": "led", "activity": "bits"'), False)
    for activity in ("", "LED", "leds", "led ", "../led", "example.js", None, 1, ["led"]):
        check(json.dumps(dict(workshop, main={"type": "workshop", "activity": activity})).encode(), False)
    for view in ({"type": "workshop"}, {"activity": "led"}, {"type": "workshop", "script": "led"},
                 dict(workshop["main"], script="example.js"), dict(workshop["main"], label="LED"),
                 dict(workshop["main"], type="action"), base["main"]):
        check(json.dumps(dict(workshop, main=view)).encode(), False)
    check(json.dumps(dict(workshop, schemaVersion="1.1.0")).encode(), False)
    for changes in (
        {"schemaVersion": "1.1.0"}, {"runtime": "^1.0.0"}, {"sdk": "^1.0.0"},
        {"runtime": "^1.0.0", "sdk": "^1.0.0"}, {"runtime": "1.1.0"}, {"sdk": "^1.2.0"},
        {"permissions": ["player.sd"]}, {"boards": []}, {"boards": ["any", "f7"]},
        {"modes": ["local"]}, {"modes": ["hybrid"]}, {"modes": ["hybrid", "local"]},
        {"modes": ["local", "hybrid", "local"]},
    ):
        item = dict(workshop, manifest=dict(workshop["manifest"], **changes))
        check(json.dumps(item).encode(), False)
    for modes in (["local"], ["hybrid"], ["hybrid", "local"]):
        check(json.dumps(dict(base, manifest=dict(base["manifest"], modes=modes))).encode(), True)
print("package checks passed")
