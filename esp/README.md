# ESP bridge

Experimental firmware. See [the UART and USB contract](PROTOCOL.md) for
setup and [installer](../installer/) for offline verification. Use an
isolated, trusted LAN. A registered receiver is required in hybrid mode.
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

## Receive a package from a phone

In local mode pair the FlipperCast bridge and phone with the Android TV
app. Offer a package from the phone, select **Receive from phone** on the Flipper,
then review and approve the installation there. See the [transfer
protocol](PROTOCOL.md#phone-to-flipper-sd-through-local-android-tv).
The ESP buffers one response at a time. It never picks an SD path.
Host tests exercise the relay with a simulated HTTP peer, including
expired offers, interrupted downloads, bad offsets and malformed chunks.
A second test links the production Flipper UART client and inbox to the ESP
relay, verifies the example FAP package byte for byte and repeats at 16 KiB.
These tests do not write to SD or open a serial port.

## Reuse and licensing

The entry point owns one sender and services both serial ports. Reuse
the protocol helpers and TV transport in an Arduino project with the
dependencies and board flags in [platformio.ini](platformio.ini).
Discovery and TLS can block. Run Cast functions on a single task. BLE
connection work runs on its own FreeRTOS task.

- [esp32-cast](https://github.com/gl0wa/esp32-cast/tree/e289e29d8e1707929378d57a4ed969424ba35969), MIT, owns mDNS filtering, Cast framing, TLS and heartbeat.
- [AtomCast](https://github.com/gl0wa/esp32-chromecast-game-experiment/tree/b54ba52d66f4f064b69e37fa8d7b415abab59951), MIT, supplied the adapted BlePad, Pad, HidPad and HID tests. See [license](LICENSE-AtomCast). No AtomCast credentials or bonds are imported. The TV can handle the legacy AtomCast namespace separately.
- ArduinoJson 6.21.6 and XboxControllerNotificationParser 1.0.5 are MIT. NimBLE-Arduino 2.6.1 is Apache-2.0 with bundled component notices.
- [Arduino-ESP32 2.0.17](https://github.com/espressif/arduino-esp32/tree/2.0.17) includes LGPL code and ESP-IDF components under their own licenses, including Espressif binary radio libraries. Rebuild with the pinned platform to relink. Review vendor terms before redistributing firmware. Hybrid also depends on proprietary Cast firmware and Google services.

## USB setup

Use the exact identified console port with the board detached from the
Flipper. Close other monitors. With pyserial 3.5 installed, run
`python3 esp/provision.py --port PORT --mode local` for Android or
`python3 esp/provision.py --port PORT --mode hybrid` for Cast.
The helper checks the bridge's status marker before prompting and hides
all settings. The marker detects mistakes, it cannot authenticate malicious
hardware. For local mode, press Enter at the address prompt to discover
a compatible TV or specify its numeric address. Re-run for a different network.
See [switching modes on the Flipper](PROTOCOL.md#local-android-tv). NVS is readable by someone
with physical access. The PlatformIO build silences
the Cast sender’s session logs. The ESP sends discovery names, TV requests
and transfer events only over the Flipper UART. Pair on the TV as described in the
[protocol](PROTOCOL.md).
