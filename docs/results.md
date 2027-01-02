# FlipperCast acceptance record

A pass covers the named path only. The physical board, emulator and desktop receiver were separate tests. Hybrid Cast now has a physical Chromecast Ultra result. The offline TV app is a separate experiment.

| Target | Build and deployment | Observed result |
| --- | --- | --- |
| Official Wi-Fi Developer Board V1, S2-WROVER N4R2 rev 0 | Public ESP image, verified flash, boot and USB diagnostics | 4 MiB flash, 2 MiB PSRAM. UART 115200, passive Wi-Fi survey, discovery, pinned TLS, local pairing, SD transfers passed. No Bluetooth |
| [Eight other profiles](hardware.md) | Public builds and image checks passed | No physical result. No smallest or most capable compact winner |
| Momentum mntm-011, API 86.0, Light 1.20.0 | Already installed. Both public FAPs copied and read back | Launcher, remote, Wi-Fi, receive-only 433.92 MHz RSSI, package install and Show on TV exercised. CLI injected button events on the actual device |
| Stock 1.5.1, API 88.2 | Both FAPs built | No boot test. [Full radio experiment](ble.md) built separately, no verified native HID host |
| Other Momentum and Unleashed | Source review only | Best effort. No cross-API binary compatibility assumed |
| Chromecast Ultra with development registration | Physical S2, Flipper and HDMI capture | All 21 app views opened. Pin restoration, title search, silent playback controls, Wi-Fi sample and receive-only Sub-GHz reading observed |
| Google TV Streamer with development registration | Earlier NOT_FOUND superseded | Launch and navigation worked after updating the receiver startup code and certificate pin. The full Ultra suite was not repeated here |
| Streamer and Shield, default media receiver | Separate LAN media control test | Generated 32 kbit/s MP3, Range GET, pause and seek to 68 s caused a request at byte 262144. Playback advanced beyond 69 s. Different sender, server and receiver from FlipperCast |
| Android TV API 34 emulator | CI APK installed and local catalogue booted | Earlier build also exercised D-pad Select, Dice, pairing confirmation, state, remote OK and revoke returning 401. Physical Streamer and Shield APK untested |
| Phone | Chrome 448 × 998, real companion with Java receiver on desktop | Import, authoring, consent and SD readback passed. No physical Pixel or camera test |
| Controllers | Built-in buttons tested. Browser and JVM simulations | External BLE, gamepad bonding, actual P2, TV remote events and reconnect unverified |

## Chromecast kit 6

The [dev.6 downloads](https://github.com/gl0wa/flippercast/releases/tag/v0.1.0-dev.6) use the
[ESP images](https://github.com/gl0wa/flippercast/actions/runs/53222381595) from 836c390,
unchanged since dev.5, and [Flipper apps](https://github.com/gl0wa/flippercast/actions/runs/53225579016)
from 61b5194. The matched S2 and Momentum launcher were installed from public artifacts and verified.
The [receiver deployment](https://github.com/gl0wa/flippercast-receiver/actions/runs/53225730270)
passed the 78 web tests. The hosted frame, channel and TV scripts matched the published source when checked.

* The physical tests used Flipper CLI button events, the UART link, a provisioned S2 and HDMI capture of a Chromecast Ultra. They do not establish native TV D-pad support. No TV package was installed. The S2 has no Bluetooth.
* Across the dev.5 and dev.6 tests, all 21 bundled cards opened from Discover, including Dice and 16 Workshop apps. Opening a view does not test every action. A pinned card returned on a new Cast session and after replacing the launcher. Up to 64 bundled digests can be pinned on the Flipper. A changed package digest needs a new pin. Imported apps relying on receiver storage can disappear on eviction or when storage is unavailable.
* After explicit session consent, the player indexed three generated MP3s in a subdirectory and filtered by a letter. A one-minute silent 24 kbit/s stream advanced. On dev.6 the player paused at 20 seconds, resumed and advanced to 35 seconds after a ten-second seek. This does not verify audible output, sustained high bitrate, Unicode search or SD removal during playback.
* Wi-Fi sampling returned aggregate data during Cast. An earlier Sub-GHz approval stopped responding and required a normal Flipper reboot. The cause was not isolated. The new approval screen polls UART while it waits. After a delayed confirmation, the Ultra displayed a fresh 433.92 MHz RSSI value and remote navigation continued. This was receive-only.
* Hybrid requires WAN for the receiver startup and a development registration on the selected TV. The bridge pins one TV certificate at a time. Recheck the intended device and renew the pin after certificate rotation. Do not disable TLS verification.

## Development kit 3

[Core](https://github.com/gl0wa/flippercast/releases/tag/v0.1.0-dev.3) and [TV](https://github.com/gl0wa/flippercast-receiver/releases/tag/v0.1.0-dev.3) now include local discovery. All 13 published downloads matched their expected SHA-256 after downloading again. The kit bootstrap passed with Momentum 011.

* [S2 build](https://github.com/gl0wa/flippercast/actions/runs/52643167975) and [FAPs](https://github.com/gl0wa/flippercast/actions/runs/52643168091) at 1d895fb were installed on the same physical pair and verified by flash and SD readback. The launcher reported 98,392 bytes free after launch. No change to Momentum or its radio stack.
* Confirming **Switch TV mode** on the Flipper restarted the bridge in local mode. Initial scans returned no results. A retry using a desktop Bonjour advertisement found the expected private address. The physical S2 paired with the production Android Java LAN bridge on desktop, received a state update and revoked. The Flipper then repeated discovery and pairing through its actual UI with USB-injected keys. The bench confirmed the matching ticket. **Stop session** and a separate **Switch TV mode** confirmation restored idle hybrid mode and Wi-Fi.
* [Android CI](https://github.com/gl0wa/flippercast-receiver/actions/runs/52643739893) at 7b9efaa built the debug APK. The verified release installed and booted on the API 34 TV emulator. The Android discovery service recorded registration and unregistration as the pairing panel opened and closed. This was a separate test. Discovery between the physical S2 and a physical Android TV remains unverified.

## Kit 2 hardware round trip

The desktop harness ran the Android Java LAN server and bridge with Chromium rendering the actual web assets. The phone and S2 paired separately. A Studio twelve-sided die survived phone → TV service → S2 → UART → Flipper SD with all 728 bytes intact. An independent developer used the published SDK. The companion imported the independent catalogue and package from files with approval. Dice is also in the bundled snapshot. A fresh SD install matched all 732 bytes. Flipper input sent the package back to the renderer, confirmed install and rolled. Neither Cast nor a physical Android TV ran this test.

SHA-256 before and after the Dice test matched for these components. The launcher example fix and readable web rebuild happened later.

| Component | SHA-256 |
| --- | --- |
| Independent package | ffc5ce71106a20705468ad908b8b147f67aa3544c3c5b4f1350091d90acd2ed6 |
| Launcher during test | 49778f6e7ffd6d003033c6742bd634d5bca01e2f39b662285e7e02ea9877fda3 |
| S2 application | 6cfcc9a22096892c330d73cd3fc1739bd70efa62a8e1525f35000158e92b8086 |
| Pages index | 7cae206825bb4efd95fbea759e9640988f81e58666ff31fc553465c3d6c1354c |
| Pages frame | c090e35a6899783fc432e4808d2d56e0e35555120eded74fd7c1ae4cfd67df90 |
| Pages channel | 0d8f2c7198bab02cab288eb41bcf191c8917d0a5d45357fca4d68d246d872234 |

The updated [FAP build](https://github.com/gl0wa/flippercast/actions/runs/52640632956) fixed a serial startup failure. The separate Show on TV application then delivered a preview to the desktop renderer. The launcher restarted with 99,200 bytes free heap. The [ESP build](https://github.com/gl0wa/flippercast/actions/runs/52639369358) stayed installed. Local mode observed 103,868 bytes minimum free heap. An earlier pinned TLS run reached 48,416 bytes minimum and a 24,564-byte largest block. These samples do not establish peak RAM or power.

## SD audio transport

Generated 24 kbit/s test tones streamed from physical SD over UART to the S2 and a LAN HTTP client. A 0–999 byte request returned 206 and exact bytes. Both full streams matched SHA-256. These are silent transport measurements.

| Bytes | Seconds | kbit/s | Longest 1 KiB read gap |
| ---: | ---: | ---: | ---: |
| 135440 | 22.89 | 47.34 | 0.27 s |
| 900512 | 151.85 | 47.44 | 0.39 s |

These earlier builds supported only a 16 KiB seek window. The [dev.4 hardware run](#silent-sd-transport) covers distant seeks, reconnect and throughput with the [new protocol](../esp/PROTOCOL.md#seekable-mp3). Full SD navigation on TV, queue, artwork, extended playback, removal and mixed-content behavior remain unverified. Never use real music in public diagnostics.

For physical acceptance, use matching S2 and launcher builds on an isolated LAN with a generated 16–24 kbit/s MP3 larger than 400 KiB. From the selected TV peer, check HEAD and compare the bytes of ranges `262144-300000`, `7-1006` and `-512` with the source. Interrupt a full GET and reconnect at a different offset. Check a full file digest and seek again after EOF. Expect 416 beyond EOF, no access from another peer and no further access after Back or idle expiry. Check actual playback and seeking on the TV separately.

## Offline acceptance still required

Use a separate isolated AP with no upstream route, DHCP and client-to-client traffic enabled. Preload the APK, a working WebView, the SD package and test tone. Disable cellular fallback. Deny both IPv4 and IPv6 egress and record aggregate denied connections at the boundary. Capture an OS-only baseline, then cold boot and pair using the numeric address. Import from file, install, roll, play, interrupt Wi-Fi, reconnect and repeat. Compare application traffic with OS traffic separately. Keep captures private. A packaged WebView and test harness cannot certify zero egress. Kit 2 needs explicit USB provisioning of a TV address and mode. Newer source includes local DNS-SD discovery and confirmed mode switching. Physical Android TV discovery remains unverified. Hybrid phone-to-SD and Flipper-driven ESP flashing remain open.

See [physical acceptance](https://github.com/gl0wa/flippercast/issues/2) and [phone transfer](https://github.com/gl0wa/flippercast/issues/3). Open items remain MVP work.

## Readable distribution

The [dev.2 APK](https://github.com/gl0wa/flippercast-receiver/actions/runs/52641888245) was downloaded from the release, checked against CI, installed and launched on the API 34 TV emulator. Local mode displayed the apps and Dice. [Pages deployment](https://github.com/gl0wa/flippercast-receiver/actions/runs/52641888176) served the checked-in frame, channel and TV SDK byte for byte. The frame SHA-256 after this intentional source change is ea31375baca8ed7b3c0fb70641732d01b0f813a5a7674963391b5de7a2fe5f3a.

Relative to receiver 6d00500, gzip on each of the three changed hybrid modules added 11,985 bytes in total, including 236 for the frame. A desktop Node VM microbenchmark parsed these three files as modules in alternation with unique trailing comments. After five warmups per build the medians of 50 samples were 0.74 and 0.96 ms. This isolates parser cost on one development machine. It excludes execution, networking, vendor CAF and actual TV hardware. The separate phone SDK and QR files grew by 331,937 bytes combined before compression on LAN HTTP.

## Receiver dev.4 with core dev.3

The [receiver build](https://github.com/gl0wa/flippercast-receiver/actions/runs/52644926292)
at 6a9a0c9 separates gamepad menu navigation from gameplay. A browser
regression replayed AtomCast conversion and verified a single P1 step,
P2 movement without P1 movement, Back and subsequent menu focus. All 16
browser and protocol tests and 22 JVM tests passed locally. The public
APK matched the release digest and launched the catalogue on the API 34
TV emulator. No physical gamepad result is implied. The matching
[Pages build](https://github.com/gl0wa/flippercast-receiver/actions/runs/52644926309)
was verified against the checked-in frame, channel and TV scripts.
The dev.3 S2 and Flipper pair passed another idle passive Wi-Fi survey by
USB and from the launcher. Survey during an active Cast session remains open.

## Core dev.4 with receiver dev.5

The [core release](https://github.com/gl0wa/flippercast/releases/tag/v0.1.0-dev.4)
uses [ESP](https://github.com/gl0wa/flippercast/actions/runs/52647888589)
and [Flipper](https://github.com/gl0wa/flippercast/actions/runs/52647888626)
builds at e6a54fd. The firmware and workflow paths match the squash merge
1c44deb. All eleven board and FAP downloads and the
[receiver APK](https://github.com/gl0wa/flippercast-receiver/releases/tag/v0.1.0-dev.5)
passed the release audit. The S2 flash verified and both Momentum FAPs
matched the SD readback. The launcher reported 97,168 bytes of free heap
after startup. The existing OS and Light stack stayed in place.

### Silent SD transport

The official S2 discovered and paired with the desktop Java test receiver.
The launcher sent a generated 24 kbit/s MP3 from microSD over UART. An HTTP
client on that paired computer verified the body without decoding or playing
it. Both runs passed HEAD, four unsatisfiable or malformed ranges, a distant
seek to byte 262144, a backward seek to byte 7, a 512-byte suffix, a dropped
response and reconnect, the full file digest and a fresh seek after EOF.

| Build | Bytes | Seconds | kbit/s | Longest interval between 1 KiB reads |
| --- | ---: | ---: | ---: | ---: |
| ba19a07 | 900512 | 188.09 | 38.30 | 0.53 s |
| e6a54fd | 900512 | 188.16 | 38.29 | 0.46 s |

The earlier image closed the URL after idle expiry on hardware. Host tests
also reproduced an early timeout when the TV drained buffered bytes slowly.
The release now uses HTTP activity for expiry, a separate 10-second UART
reply timeout and a keepalive for the launcher. Host tests cover a 90-second
buffer drain, failed HTTP header writes and expiry 55 seconds after progress.

On e6a54fd the physical pair accepted HEAD 40 seconds after the last SD
read, then returned the exact bytes at 400000–401024 after 76 seconds
without any file reads. Back closed the URL while the session stayed
connected. S2 minimum free heap was 92,552 bytes since boot. The launcher
stopped the session and switched back to hybrid. USB reported Wi-Fi
connected and idle after reboot. These tests did not launch a Cast app.

### TV and phone

The [APK build](https://github.com/gl0wa/flippercast-receiver/actions/runs/52647530034)
at cf1760e ran on a fresh API 34 TV emulator installation. D-pad input selected
the independent Dice snapshot, approved installation, opened the app and
rolled. The [Pages deployment](https://github.com/gl0wa/flippercast-receiver/actions/runs/52647530021)
matched the source index, frame, channel, TV SDK and TV script byte for byte.
Both public catalogue landing pages, QR PNGs and indexes matched source.

The 22 browser and protocol tests passed on macOS and Linux. A new offline
test at db6245a intercepted requests from clean phone and TV contexts.
The only attempted external request followed explicit web import consent
and was denied. Draft backup, restore in a fresh context, TV installation,
update and keyboard input passed. This covers browser behavior. Physical
WAN isolation, TV playback, continuous buffering, physical keys, card
removal and a multi-track SD queue still require separate evidence.
