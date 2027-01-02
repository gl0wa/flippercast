# FlipperCast

Use a Flipper Zero and a Wi-Fi board as a Chromecast remote. Open 21 bundled apps, search the Flipper microSD for MP3s and pin favourites. Google Cast is the only TV path. Use built-in Cast or an HDMI Chromecast. Nothing needs installing on the TV.

**Development preview.** Tested with an official ESP32-S2 Wi-Fi Developer Board, Momentum 011 and a registered Chromecast Ultra. Cast needs internet access to start, an authorized Chromecast, a registered receiver ID and an enrolled TV. Registration is in development. Downloading these builds alone does not grant access. See [registration](https://github.com/gl0wa/flippercast-receiver#hybrid-registration-for-development) and [board setup](esp/).

## Try it on a provisioned Chromecast

1. On the Flipper open **Apps → GPIO → FlipperCast → Connect to TV**. Press OK to scan. Choose the configured TV. Only approve replacement if you intend to interrupt its current session.
2. Keep the launcher open. Use the **Flipper** arrows and OK to open a card. Tap Back to see details, then choose **Pin to Flipper**. Hold Back to leave remote control. Pins identify exact bundled releases on microSD. Imported packages can depend on receiver storage.
3. For music, open **SD MP3 Player → Browse SD**. Hold OK on the Flipper to share titles and playback for this session. Use the on-screen search keys. The scanner prioritizes the SD folder `000-FlipperCast` and checks up to 128 tracks within its directory, entry and memory limits. Streaming is experimental.
4. For a receive-only **Sub-GHz** reading, select Sample, hold OK to review on the Flipper and tap OK to confirm once. Press Back to cancel.

[Measured results](docs/results.md) · [Release checks](docs/quality.md) · [Wiring](docs/hardware.md) · [BLE support](docs/ble.md) · [Decisions and licences](docs/decisions.md)

## Play in a browser

Open the [TV catalogue](https://gl0wa.github.io/flippercast-receiver/tv/) on a computer.
Open **Controller Hub** and choose **Play Star Chase**.
P1 uses the arrow keys and P2 uses WASD. The first player to collect five stars wins.
For a one-button demo, open **Dice Roller** from the independent catalogue and choose **Roll**.

Browser saves stay in this browser profile. No Cast device, Flipper or account is required.
The initial page loads from GitHub Pages. The browser is a preview and cannot start a Chromecast without internet.

## Download a matched kit

From this checkout with Python 3.9+ run the following command.

```sh
python3 bootstrap.py
```

This downloads the official S2 image and stock 1.5.1 FAPs to a new flippercast-kit directory. It verifies [pinned digests](downloads.sha256) before publishing the directory and never flashes hardware. Use `--firmware mntm-011` for Momentum 011 and `--help` for the other board profiles. The kit contains exactly two archives. No TV developer options or debugging connection is needed.

* [Core dev.8](https://github.com/gl0wa/flippercast/releases/tag/v0.1.0-dev.8) · [Public builds](https://github.com/gl0wa/flippercast/actions) · [ESP source and provisioning](esp/) · [USB installer and recovery](installer/) · [FAPs and client](flipper/)
* [Browser Studio](https://gl0wa.github.io/flippercast-receiver/studio/) · [Cast console settings and launch checklist](https://github.com/gl0wa/flippercast-receiver#hybrid-registration-for-development)
* [SDK 1.1](https://github.com/gl0wa/flippercast-sdk/tree/bd73d4f16192ffd62c3680626453e17ddec90072) · [Reference apps and Workshop](https://github.com/gl0wa/flippercast-apps/tree/1952de989ca002d3b7bc35c8e15f885cb58fae4f) · [Official index](https://gl0wa.github.io/flippercast-catalog/catalog.json) · [Independent Dice index](https://gl0wa.github.io/flippercast-dice/catalog.json)

## If the connection fails

* Check that the TV is awake and that Cast and the Wi-Fi board can see each other on the LAN.
* The bridge remembers up to two enrolled TVs. Their short-lived certificates can renew automatically. If **TV not verified** appears, check the selected TV and retry. For a new device or a changed identity, follow [USB setup](esp/#usb-setup). Existing dev.7 boards need one connection while their old pin is still current to migrate without USB setup.
* If another app is active, confirm replacement on your Flipper within five seconds only if you intend to interrupt it. If the prompt expires, select the TV again.

## Make your own app

Open [Studio](https://gl0wa.github.io/flippercast-receiver/studio/) in a browser. Create a Pocket Dice variant, use a unique reverse-DNS ID and change Sides to 12. Supply author, licence, source and version. Validate and simulate OK. Export the package and catalogue. Copy the package to microSD, use **Install from SD** on the Flipper and choose it in **Installed apps** while connected. Review the TV prompt. Studio does not control the TV. Independent catalogues need no central approval. Official submissions require an explicit GitHub action and maintainer review.

The [registered frame](https://gl0wa.github.io/flippercast-receiver/) loads on demand. The wire value `hybrid` means Google Cast. Keep existing Cast registrations and package identifiers. There is no local TV installation or alternate pairing server. Do not put an App ID, test serial or credentials in a package. See the [protocol](esp/PROTOCOL.md) and [external requests](https://github.com/gl0wa/flippercast-receiver#network-and-trust).

[Core](https://github.com/gl0wa/flippercast) · [Receiver](https://github.com/gl0wa/flippercast-receiver) · [SDK](https://github.com/gl0wa/flippercast-sdk) · [Apps](https://github.com/gl0wa/flippercast-apps) · [Catalogue](https://github.com/gl0wa/flippercast-catalog) · [Dice](https://github.com/gl0wa/flippercast-dice)

MIT licensed. Third-party components retain their own terms.
