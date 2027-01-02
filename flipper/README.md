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
flipper/test-music.sh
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

## Chromecast with one launcher

Use a Chromecast or TV with Google Cast, the matching ESP bridge firmware
and a registered Cast Web Receiver. Nothing needs to be installed on the TV.
Open **Connect to TV**, choose your TV and stay in **TV remote**.

* On Discover press OK on an app. Press Back for its details and **Pin to Flipper**. The SD stores up to 64 package digests. On the next connection the TV checks each matching bundled package before restoring it to Installed. Pins grant no hardware access.
* Open **SD MP3 Player → Browse SD**. Hold OK on the Flipper to share MP3 titles and enable playback on this TV for this connection. Back or a 30-second timeout declines until reconnection. Only approve on a trusted LAN.
* Move through the results or use the on-screen letters to search. OK on a title requests playback. Use + to queue. Tap Back to leave the player. Keep the launcher running during playback.
* The scanner prioritizes the optional /ext/000-FlipperCast folder, then searches up to six levels deep. It indexes up to 128 tracks, subject to a bounded name pool and traversal budget. Use short folder names for large collections. Playback depends on the TV accepting a LAN media stream. The manual Stream MP3 picker is also available.

## Use

Provision the [ESP bridge](../esp/PROTOCOL.md) first. Use USART at
115200 8N1 with 3.3 V logic, TX pin 13 to board RX, RX pin 14 to board TX,
and common ground. Follow the specific board power and wiring guide.
The client suspends expansion detection while running and restores it on exit.

* Start with **Connect to TV**. Press OK to check the ESP board, then
  follow the prompts for Cast. The filled dot means the bridge sent a
  recent status update. **Diagnostics** shows the board, Wi-Fi and TV status. If the
  board stops replying, check its power and GPIO connection. If Wi-Fi is
  offline, check the board's network setup. Press OK to check again.
* Use Up and Down to scroll, OK to select and Back to leave a screen.
  The bar on the right shows where you are in longer lists. If no TVs appear,
  check that both devices are on the same network and press OK to retry.
* **Find Cast TVs** lists up to eight targets. Choose one with OK. If the TV
  is in use, check the TV name and press OK again before the 5.5-second
  countdown ends to replace its current app. Back cancels. If time runs
  out, select the TV again. The launcher never confirms automatically.
* **TV not verified** means the bridge could not confirm the receiver identity.
  Check the selected TV and retry. A remembered TV can renew its TLS certificate
  without a USB update. A new or reset TV needs [USB setup](../esp/README.md#usb-setup).
  **Cast connect failed** is a general connection error. Check that the TV
  is awake and on the same network, then retry. Older bridge firmware can
  also report certificate problems this way.
* **Upgrading a bridge**. Current firmware reuses a saved, valid Cast profile.
  On older firmware, **Connect to TV** may first ask you to stop an old
  session. **Restore Cast** asks before restarting with saved Cast settings.
  If **Cast setup** appears, connect the ESP to your computer and run
  [USB setup](../esp/README.md#usb-setup). There is no switch away from Cast.
* Once connected, **TV remote** replaces **Connect to TV**. Arrows move
  and OK selects. Tap Back to go back on TV. Hold Back for the Flipper menu.
  If the connection drops, follow the prompts to reconnect.
  The remote names the current TV screen when available. For a
  pending TV request, hold OK within 15 seconds to review. Only the Flipper
  user can choose an SD file or approve a controller or Sub-GHz action.
  **Stop session** asks for confirmation before contacting the bridge.
* Copy a validated SDK `release.json` and its sibling `*.fcp.json` to the SD.
  In **Install from SD** choose the release. The launcher checks its exact
  size, SHA-256 and manifest equality. A checksum does not authenticate the
  publisher. Choosing the raw package instead requires an explicit sideload
  warning. Review the ID, claimed source, version and permissions.
  Packages must support Cast (the SDK calls it `hybrid`).
* **Installed apps** revalidates the package and checksum. OK reviews and
  sends it to the active TV, Left offers removal. Approve on TV when asked.
  The launcher stages installs at `/ext/apps_data/flippercast/install.tmp` and
  checks the bytes before publishing under `installed/<id>@<version>@<sha256>.fcp.json`.
  Earlier versions remain available for rollback. Unfinished staging files
  stay out of the library and are overwritten on the next install.
  Source after dev.4 creates the final file exclusively, syncs and verifies it
  again. Allow free space for both copies. A power cut during the final copy
  can leave an incomplete entry that blocks a retry. If verification fails,
  back up the card, move only that damaged file outside the installed directory
  with a file manager, then retry with a verified release.
* **Stream MP3** sends only the selected audio bytes after confirmation.
  Use a low-bitrate 16–24 kbit/s test file, up to 256 MiB, on an isolated LAN.
  No filename or directory listing is transmitted. Tags embedded inside the
  audio travel with the file. With a matching bridge, the TV can request
  any byte range while the launcher keeps this file open, including after
  reaching EOF. During playback the remote still controls the TV. Hold Back
  to open the Flipper menu and choose **Stop MP3** to close the file and
  cancel access. If the audio URL expires, select the file again.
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
Open once with `fc_open()`, check for NULL and request `FcStatus`. Poll
`fc_poll(c)` in the app thread. Check for Wi-Fi and `mode: hybrid` before
calling `fc_launch(c, -1, false)` or, while playing, `fc_input(c, FcOk)`.
Finish with `fc_close(c)`. Poll results borrow storage until the next poll. No callback
executes application code in the UART interrupt. Sending a command does not
imply success. Wait for status or an error. Never auto-confirm replacement.

**Show on TV** asks before sending the built-in Two Dice package, which has
no requested permissions. Start a session in FlipperCast first, or allow the
example to launch a previously selected idle Cast TV. It uses
`fc_start` and `fc_ack` with a read callback over immutable package bytes.
The launcher uses the same helpers for an installed package. Each ACK must
match the exact next offset. After the final ACK, wait for the bridge's
`done` before calling this a delivered transfer. A transfer is separate
from the receiver's approval, installation or playback.

For seekable audio use `fc_start_audio` and handle `audio_get` with
`fc_audio_get` over the approved file. Keep handling `ack` for fallback
to older bridges. Reset your watchdog on `audio_alive`. Close the file on `audio_closed`, abort, timeout or error.

The [UART contract](../esp/PROTOCOL.md) covers begin/chunk/end, the
generic selected track and Sub-GHz samples. The Flipper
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
unexpected permissions and unsafe release paths. The launcher checks
Cast compatibility before installing or sending a package.
Full catalogue ingestion and native BLE central mode
are outside this launcher build. SHA-256 attribution is in [vendor](vendor/).
