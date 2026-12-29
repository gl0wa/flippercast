# FlipperCast for Flipper Zero

Build both external applications with public SDKs. Hardware status remains experimental.

| Build argument | Firmware | API |
| --- | --- | --- |
| stock | official 1.5.1 | 88.2 |
| mntm-011 | Momentum mntm-011 | 86.0 |

From the repository root on x86-64 Linux or Apple Silicon macOS with Git,
Python 3, venv, a C compiler, curl and shasum installed, run these commands.

```sh
flipper/test.sh
flipper/build.sh stock
flipper/build.sh mntm-011
```

[Public CI](https://github.com/gl0wa/flippercast/actions/workflows/flipper.yml)
runs the same scripts. Each build uses an isolated Python environment,
checks the SDK, compiler and Python wheels against pinned SHA-256 values,
and records the commit, tool versions, API and hashes in
`flipper/dist/<build argument>/`. Choose the matching artifact. Run
`shasum -a 256 -c SHA256SUMS` inside it before copying `flippercast.fap`
to `/ext/apps/GPIO` and `show_on_tv.fap` to `/ext/apps/Examples`.
Only the FAPs are needed on the device. Neither build flashes hardware.

## Use

Provision the [ESP bridge](../esp/PROTOCOL.md) first. Use USART at
115200 8N1 with 3.3 V logic, TX pin 13 to board RX, RX pin 14 to board TX,
and common ground. Follow the specific board power and wiring guide.
The client suspends expansion detection while running and restores it on exit.

* Open **Diagnostics** and press OK. A filled dot means recent UART activity.
  The bridge selects local or hybrid mode through explicit provisioning.
* **Pair local TV** takes the six digits displayed on Android TV. Use arrows,
  press OK and match the six-character ticket before confirming on TV.
  **Find Cast TVs** lists up to eight hybrid targets. Select with OK.
  Replacing a running session requires separate confirmation within 5.5 seconds.
* **TV remote** sends arrows, OK and Back. Hold Back to return to the menu.
  The remote displays the TV screen and focus index when available. For a
  pending TV request, hold OK within 15 seconds to review. Only the Flipper
  user can choose an SD file or approve a controller or Sub-GHz action.
  **Stop session** asks for confirmation before contacting the bridge.
* Copy a validated SDK `release.json` and its sibling `*.fcp.json` to the SD.
  In **Install from SD** choose the release. The launcher checks its exact
  size, SHA-256 and manifest equality. A checksum does not authenticate the
  publisher. Choosing the raw package instead requires an explicit sideload
  warning. Review the ID, claimed source, version and permissions.
* **Installed apps** revalidates the package and checksum. OK reviews and
  sends it to the active TV, Left offers removal. Approve on TV when asked.
  Installs stage at `/ext/apps_data/flippercast/install.tmp`, sync, check the staged bytes and rename
  to `installed/<id>@<version>@<sha256>.fcp.json` in the same data directory.
  Previous versions remain available for rollback. Unfinished staging files
  stay out of the library and are overwritten on the next install.
* **Stream MP3** sends only the selected audio bytes after confirmation.
  Use a low-bitrate 16–24 kbit/s test file, up to 256 MiB, on an isolated LAN.
  No filename or directory listing is transmitted. Tags embedded inside the
  audio travel with the file. OK asks the receiver to toggle playback during streaming. Back aborts a transfer. Playback, seeking and
  sustained throughput depend on the receiver and require hardware tests.
* **Controller hub** uses the Flipper as P1 and the bridge BLE host as P2.
  OK opens a 30-second pairing window, Left cancels, Right asks to forget.
  Up tests P1. Down shows both P2 sticks and four live button indicators. The ESP32-S2 has no BLE host.
  **Wi-Fi survey** requests a passive survey and shows peak RSSI and age.
* **Sub-GHz RSSI** samples the internal radio at 433.92 MHz with the stock
  270 kHz OOK preset. The launcher checks firmware region permission and
  hardware frequency validity before each reading. OK asks for one sample.
  In an active session the approval also covers forwarding one RSSI value
  in dBm to TV. The last three readings stay in RAM. No packet decoding,
  payload capture, raw signal transfer or RF transmission is performed.

## Native integration

Copy [client](client/) and [vendor](vendor/), preserving their relative
paths. Include `client/*.c` and `vendor/sha256.c` in your FAP manifest.
[Show on TV](example/show.c) is a separate application using the same API.
Open once with `fc_open()`, check for NULL, call `fc_launch(c, -1, false)`
or `fc_input(c, FcOk)`, poll `fc_poll(c)` in the app thread, then
`fc_close(c)`. Poll results borrow storage until the next poll. No callback
executes application code in the UART interrupt. Sending a command does not
imply success. Wait for status or an error. Never auto-confirm replacement.

**Show on TV** asks before sending the built-in Two Dice package, which has
no requested permissions. Start a session in FlipperCast first, or allow the
example to launch a previously selected idle hybrid TV. It uses
`fc_start` and `fc_ack` with a read callback over immutable package bytes.
The launcher uses the same helpers over one open SD file. Each ACK must
match the exact next offset. After the final ACK, wait for the bridge's
`done` before calling this a delivered transfer. A transfer is separate
from the receiver's approval, installation or playback.

The [UART contract](../esp/PROTOCOL.md) covers begin/chunk/end, the
generic selected track, local pairing and Sub-GHz samples. The Flipper
accepts TV `request.action` values `pair`, `cancel` and `forget` for player 2,
`scan` for band `subghz`, `player` with command `list`, and `package`.
Each offers a local review. A request never supplies an SD path. No
receiver feedback is required for direct menu operation.

The [SDK](https://github.com/gl0wa/flippercast-sdk) validator remains the
authoritative publisher and TV check. This bounded launcher subset accepts
v1.0.0, runtime and SDK ^1.0.0, boards ["any"], printable ASCII metadata,
up to 127 JSON nodes, six nesting levels and 16 KiB per document subject
to available heap. It accepts literal UTF-8 on UART but no Unicode escapes.
It rejects duplicate keys, unknown fields, scripts, URLs as entry points,
unexpected permissions, incompatible known modes and unsafe release paths.
Full catalogue ingestion, phone-to-SD writes and native BLE central mode
are outside this launcher build. SHA-256 attribution is in [vendor](vendor/).
