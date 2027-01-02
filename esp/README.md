# ESP bridge

Experimental firmware. See [the UART and USB contract](PROTOCOL.md) for
setup and [installer](../installer/) for offline verification. Use an
isolated, trusted LAN. The bridge launches a registered Cast Web Receiver
on Chromecast. Nothing needs to be installed on the TV.
No credentials, receiver IDs or default TV addresses ship in the binary.

From the repository root, with Python 3 and a fresh virtual environment:

```sh
python3 -m pip install platformio==6.2.0
pio run -d esp -e flipper-s2
esp/tests/run.sh flipper-s2
python3 installer/flash.py pack flipper-s2 dist/flipper-s2
```

The host tests use C17, C++14 and libmbedcrypto (Ubuntu libmbedtls-dev or
Homebrew mbedtls@3). Replace the environment in all commands to build
another target. The public ESP bridge workflow builds one artifact per
profile, including the four images, SHA-256 manifest, dependency list,
source revision and license notices. Compare the manifest digest against
the trusted Actions job summary before installing.

| Profile | Board | ESP RX ← Flipper TX 13 | ESP TX → Flipper RX 14 |
|---|---|---:|---:|
| flipper-s2 | Official ESP32-S2-WROVER N4R2 | 44 | 43 |
| wroom | ESP32-WROOM-32 DevKit 4 MB | 16 | 17 |
| s3-n8, s3-n16r8 | S3 DevKitC-1 | 18 | 17 |
| atoms3, atoms3-lite | AtomS3, AtomS3 Lite, Grove | 1 | 2 |
| xiao-c3 | XIAO ESP32-C3 | 20 (D7) | 21 (D6) |
| xiao-s3 | XIAO ESP32-S3 | 44 (D7) | 43 (D6) |
| supermini-c3 | C3 SuperMini 4 MB DIO candidate | 20 | 21 |

Use common ground and 3.3 V logic. On external boards use separate USB
power, leave both positive supply pins disconnected and verify board
markings before wiring. Native USB CDC except WROOM (USB-UART). The
official S2 maps USART through its existing header, as in
[Flipper firmware](https://github.com/flipperdevices/blackmagic-esp32-s2/blob/dev/main/usb-uart.c).
The S2 has no BLE. Other profiles include an experimental BLE central.
All use the same 3 MiB application partition, even on larger flash parts.
Compilation alone does not establish hardware support.

## USB setup

1. Detach the ESP from the Flipper, identify its USB console port and close
   other monitors. Install pyserial 3.5 in the Python environment.
2. Run `python3 esp/provision.py --port PORT` from the repository root.
   Existing scripts can keep `--mode hybrid`, the Cast wire identifier.
3. Enter the registered eight-hex-digit Cast app ID, the verified SHA-256
   fingerprint of the Chromecast TLS leaf certificate (64 hex digits, no
   separators), then Wi-Fi SSID and password. Wait for save and restart.
   Reconnect the Flipper and discover the Chromecast on the same LAN.

**Certificate rotation.** Cast leaf certificates can change. If the bridge
reports `certificate`, check the device identity and current
leaf fingerprint on TCP 8009 through a trusted, independent channel. Discovery
and an unauthenticated network probe alone cannot verify identity. After
verifying a new fingerprint, rerun USB setup. The bridge never learns or
replaces a pin automatically. A generic `connect` error does not indicate
a pin mismatch. The legacy explicit `UNVERIFIED` option is
for isolated development only and disables peer authentication.

**Upgrades.** Existing Cast settings keep their trust policy. A former
local profile resumes Cast only with valid Wi-Fi settings, app ID and pin.
The ESP ignores the old address without rewriting NVS. A bridge reporting
`mode: setup` needs USB provisioning.

The helper checks the bridge's status marker before prompting and hides
all settings. The marker detects port mistakes but cannot authenticate
hardware. Someone with physical access can read NVS. The PlatformIO build
silences Cast session logs. Discovery labels, TV requests and transfer
events stay on the Flipper UART.

## Reuse and licensing

The entry point owns one sender and services both serial ports. Reuse
the protocol helpers and TV transport in an Arduino project with the
dependencies and board flags in [platformio.ini](platformio.ini).
Discovery and TLS can block. Run Cast functions on a single task. BLE
connection work runs on its own FreeRTOS task.

- [esp32-cast](https://github.com/gl0wa/esp32-cast/tree/e289e29d8e1707929378d57a4ed969424ba35969), MIT, owns mDNS filtering, Cast framing, TLS and heartbeat.
- [AtomCast](https://github.com/gl0wa/esp32-chromecast-game-experiment/tree/b54ba52d66f4f064b69e37fa8d7b415abab59951), MIT, supplied the adapted BlePad, Pad, HidPad and HID tests. See [license](LICENSE-AtomCast). No AtomCast credentials or bonds are imported.
- ArduinoJson 6.21.6 and XboxControllerNotificationParser 1.0.5 are MIT. NimBLE-Arduino 2.6.1 is Apache-2.0 with bundled component notices.
- [Arduino-ESP32 2.0.17](https://github.com/espressif/arduino-esp32/tree/2.0.17) includes LGPL code and ESP-IDF components under their own licenses, including Espressif binary radio libraries. Rebuild with the pinned platform to relink. Review vendor terms before redistributing firmware. Cast also depends on proprietary Cast firmware and Google services.
