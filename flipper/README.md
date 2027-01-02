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

## Chromecast with one launcher

Use the Hybrid setting with the matching bridge firmware and a registered Cast receiver. No TV app installation or Android pairing is needed. Open **Connect to TV** and choose your TV. Stay in **TV remote**.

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
  follow the prompts for your TV mode. The filled dot means recent serial
  activity. **Diagnostics** shows the board, Wi-Fi and TV status. If the
  board stops replying, check its power and GPIO connection. If Wi-Fi is
  offline, check the board's network setup. Press OK to check again.
* Use Up and Down to scroll, OK to select and Back to leave a screen.
  The bar on the right shows where you are in longer lists. If no TVs appear,
  check that both devices are on the same network and press OK to retry.
* **Switch TV mode** restarts an idle provisioned hybrid bridge in local mode.
  Only explicit confirmation can switch it back. A local-only board needs USB
  setup for hybrid. Keep the receiver pairing panel open. Choose **Find local TVs**,
  match its address, enter the six digits and compare tickets. Discovery requires
  a receiver with DNS-SD. For the dev.2 APK or networks blocking multicast,
  provision a numeric IPv4 address and use **Pair local TV**.
* **Pair local TV** takes the six digits displayed on Android TV. Use Up
  and Down to change a digit and Left and Right to move. Press OK once.
  Compare the six-character ticket with the TV. Only if they match, use
  **the TV’s own remote** to accept. Back leaves the screen without approving.
  The launcher waits 20 seconds for a ticket and 60 seconds for confirmation.
  On timeout, press OK to enter the current TV code again.
  **Find Cast TVs** lists up to eight hybrid targets. Select with OK.
  Replacing a running session requires separate confirmation within 5.5 seconds.
* Once connected, **TV remote** replaces **Connect to TV**. Arrows move
  and OK selects. Tap Back to go back on TV. Hold Back for the Flipper menu.
  If the connection drops, follow the prompts to reconnect.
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
  reaching EOF. The display shows the SD read position. OK asks the TV to
  toggle playback. Back closes the file and cancels access. After 55 seconds
  of HTTP inactivity, select the file again. The [S2 transport test](../docs/results.md#silent-sd-transport)
  covered byte seeking and throughput with a desktop client. Physical TV
  playback and buffering remain unverified.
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

## Receive from phone on local Android TV

1. Pair the phone and ESP bridge separately with the same local Android TV.
   Keep the TV app open. Use a trusted isolated LAN. Android serves the
   companion over plain HTTP.
2. Offer one SDK package from the phone. The TV keeps the original UTF-8 bytes
   in memory for up to 120 seconds. A **Phone offer** heading on the Flipper
   indicates a pending transfer. There is no automatic download or dialog.
3. From **TV remote** hold Back to return to the menu. Choose **Receive from
   phone** (Up once from the first item). Check the size and SHA-256 prefix.
   Left rejects the offer. Back leaves it pending. Press OK to request the
   bytes in RAM, or Back during transfer to cancel.
4. The launcher checks the exact digest, local compatibility, schema and
   permissions. Review the name, ID, claimed source, version and permissions.
   Press **Install** to write to SD. Back during review rejects without writing.
   The digest identifies the offered bytes. It cannot establish the publisher.
5. The phone receives the result through its paired session. Open **Installed
   apps** to send the package to the TV separately. An SD install never
   launches the package. Duplicate files stay untouched.

The [UART protocol](../esp/PROTOCOL.md) uses `sd_offer` for the size and
digest, `sd_get` for each requested offset and `sd_data` for up to 240 bytes
in padded base64. Only the original digest and an `sd_result` status of
`installed`, `rejected` or `failed` return to the sender. A dropped result
can leave the phone reporting failure after a successful install. Check the
Flipper library before retrying. No remote file paths or SD listings are used.

Each chunk must arrive within ten seconds. An invalid offset, unavailable
heap, hash mismatch, incompatible package, expired transfer or failed SD
write stops the operation. Allow space for two copies in RAM during validation.
A new offer may be needed after a disconnect. The host tests exercise a
16 KiB package, invalid base64, out-of-order data, corruption, rejection,
expiry, short writes and interrupted installs.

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
The launcher uses the same helpers for an installed package. Each ACK must
match the exact next offset. After the final ACK, wait for the bridge's
`done` before calling this a delivered transfer. A transfer is separate
from the receiver's approval, installation or playback.

For seekable audio use `fc_start_audio` and handle `audio_get` with
`fc_audio_get` over the approved file. Keep handling `ack` for fallback
to older bridges. Reset your watchdog on `audio_alive`. Close the file on `audio_closed`, abort, timeout or error.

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
Full catalogue ingestion and native BLE central mode
are outside this launcher build. SHA-256 attribution is in [vendor](vendor/).
