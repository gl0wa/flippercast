# ESP USB installer

Use this for the **ESP board only**. See the [board guide](../docs/hardware.md)
for exact variants, ports, download buttons, power and recovery. Install from
a trusted checkout. All examples start at the repository root.

## Verify a CI build without connecting hardware

1. Choose a trusted commit in [ESP bridge runs](https://github.com/gl0wa/flippercast/actions/workflows/esp.yml).
   Check owner, branch, revision and successful job. Download the matching
   `esp-<profile>-<commit>` artifact. Extract it into an empty directory.
2. Copy the **manifest.json SHA-256** for that profile from the workflow
   summary or packaging log. The ZIP digest and firmware digest are different.
   Checksums inside a downloaded bundle alone cannot authenticate its origin.
3. Replace the example profile, path and digest below. `check` uses only
   Python's standard library and never opens a port.

```sh
profile=flipper-s2
bundle="$HOME/Downloads/esp-$profile"
digest='paste the trusted 64 hex digits here'
python3 installer/flash.py check "$profile" "$bundle" --sha256 "$digest"
```

The installer pins the partition table and OTA initializer. It checks size
limits, ESP image types, chip and flash headers, embedded SHA-256 and the
canonical manifest for all four images. Files, sizes, hashes, profile and
offsets must match. Only these files and offsets can be written.

| File | ESP32, S2 | S3, C3 | End exclusive |
| --- | ---: | ---: | ---: |
| `bootloader.bin` | 0x1000 | 0x0000 | 0x8000 |
| `partitions.bin` | 0x8000 | 0x8000 | 0x9000 |
| `boot_app0.bin` | 0xe000 | 0xe000 | 0x10000 |
| `firmware.bin` | 0x10000 | 0x10000 | 0x310000 |

These are separate Arduino images. **Never write firmware.bin at zero.**
The [huge_app layout](https://github.com/espressif/arduino-esp32/blob/2.0.17/tools/partitions/huge_app.csv)
has one 3 MiB app slot, even on larger modules. There is no automatic
rollback. No full erase is requested. Sectors at 0x9000–0xdfff (NVS in
this layout) are skipped. Existing data may be lost or remain readable,
especially across a layout change. Keep a private backup and original
recovery image before proceeding.

## Install deliberately

Use a separate Python 3.11+ environment for [esptool](https://docs.espressif.com/projects/esptool/en/latest/esp32/esptool/scripting.html).
Disconnect the ESP from the Flipper and remove accessories. Close all
serial monitors. Identify the board by markings and compare port lists
before attaching, after attaching and again in download mode. Use only
the exact newly identified ESP port. Device paths may contain private IDs.

```sh
python3 -m venv "$HOME/.venvs/flippercast-flash"
. "$HOME/.venvs/flippercast-flash/bin/activate"
python -m pip install -r installer/requirements.txt
python -m serial.tools.list_ports -v
```

After backup, enter the board's download mode. Opening the specified port
can reset its device. Do this only on a dedicated development board with
exclusive access. If uncertain, disconnect it and repeat identification.

```sh
port='replace with the exact listed local port'
python installer/flash.py flash "$profile" "$bundle" --sha256 "$digest" --port "$port"
```

The installer repeats verification, holds the checked bytes in RAM, probes
the chip, refuses protected devices and checks flash capacity using an
in-memory stub. It cannot distinguish PCB revisions, antenna routing or
PSRAM options. Read the label again before typing the exact prompted
`FLASH <profile> <port>`. Any other answer cancels before writing.
The same connection handles write, esptool verification and reset.
If interrupted or cancelled, release BOOT and reset manually. After an
interrupted write, re-enter download mode and reinstall a known-good bundle
for that exact board. Never override a mismatch. See [recovery](../docs/hardware.md#recovery).

## Local build and tests

Use PlatformIO Core 6.2.0 in a build environment with default package paths.
Set `PLATFORMIO_CORE_DIR` if the core is outside `~/.platformio`.
Use a fresh destination each time. The pack step takes bootloader,
partitions and application from one named environment and boot_app0 from
the installed Arduino framework. It prints the digest for this local build.

```sh
profile=flipper-s2
pio run -d esp -e "$profile"
python3 installer/flash.py pack "$profile" "esp/dist/$profile"
python3 -m unittest discover -s installer -v
```

The offline tests use synthetic files and a simulated esptool connection.
They cannot establish board compatibility or successful physical flashing.
