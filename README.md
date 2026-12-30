# FlipperCast

Browse a TV catalogue, build an app on a phone and send a reviewed package to Flipper Zero microSD. The Flipper owns the install decision. An ESP board carries commands between UART and the TV. No operator backend or telemetry.

**Development preview.** The official S2 and Momentum 011 passed a local desktop-assisted hardware round trip. Physical TV acceptance remains open. See [measured results](docs/results.md), [release checks](docs/quality.md), [wiring](docs/hardware.md), [BLE support](docs/ble.md) and [decisions and licences](docs/decisions.md).

## Play in a browser

Open the [TV catalogue](https://gl0wa.github.io/flippercast-receiver/tv/) on a computer.
Select **Controller Hub**, choose **Install on TV**, confirm, open it and choose **Play Star Chase**.
P1 uses the arrow keys and P2 uses WASD. The first player to collect five stars wins.
For a one-button demo, install **Dice Roller** from the independent catalogue and choose **Roll**.

In this demo, “Install on TV” saves the app in the browser. No Cast device, Flipper or account is required.
The initial page loads from GitHub Pages. Use the Android build below for a cold start without WAN.

## Download a matched kit

From this checkout with Python 3.9+ run the following command.

```sh
python3 bootstrap.py
```

This downloads the official S2, stock 1.5.1 FAPs and Android TV debug APK to a new flippercast-kit directory. It verifies [pinned digests](downloads.sha256) before publishing the directory and never flashes hardware. Use `--firmware mntm-011` for Momentum 011 and `--help` for the other board profiles. Debug signing keys can differ between builds. Export data before uninstalling an older APK.

* [Core dev.4](https://github.com/gl0wa/flippercast/releases/tag/v0.1.0-dev.4) · [Public builds](https://github.com/gl0wa/flippercast/actions) · [ESP source and provisioning](esp/) · [USB installer and recovery](installer/) · [FAPs and client](flipper/)
* [Local TV dev.5](https://github.com/gl0wa/flippercast-receiver/releases/tag/v0.1.0-dev.5) · [Android setup](https://github.com/gl0wa/flippercast-receiver/tree/main/android) · [Phone manual](https://github.com/gl0wa/flippercast-receiver/tree/main/web/phone) · [Hybrid console settings and launch checklist](https://github.com/gl0wa/flippercast-receiver#hybrid-registration-for-development)
* [SDK 1.0.0](https://github.com/gl0wa/flippercast-sdk/releases/tag/v1.0.0) · [Reference apps 1.0.0](https://github.com/gl0wa/flippercast-apps/releases/tag/v1.0.0) · [Official index](https://gl0wa.github.io/flippercast-catalog/catalog.json) · [Independent Dice index](https://gl0wa.github.io/flippercast-dice/catalog.json)

## Five-minute local demo after setup

1. On a trusted isolated LAN, open the sideloaded Android TV app. Provision the bridge once using `python3 esp/provision.py --port PORT --mode local`. Use the actual identified USB port and leave the address blank for discovery. An already provisioned idle hybrid bridge can use **Switch TV mode** on Flipper. Confirm the restart. No internet is needed for local operation.
2. Open the pairing panel with Menu or long Select. Choose **Find local TVs** on Flipper. Match the address shown on TV, enter the digits and compare tickets before confirming. Retry an empty scan with the panel open. When multicast is unavailable provision a numeric IPv4 address and use **Pair local TV**. Reopen pairing for the phone, scan the QR or type the address and repeat the check.
3. In **Catalogues**, inspect the independent Dice snapshot or import its index and package files. Check the source and permissions. Confirm the TV catalogue change. Choose **Send to Flipper SD** and confirm the offer.
4. Within two minutes choose **Receive from phone** on the launcher. Compare the digest and approve on the Flipper. Check the phone result. In **Installed apps**, send Dice to the TV, review and open it. Use **TV remote** and OK to roll. Hold Back to return.
5. Try **Wi-Fi survey** for sampled channel strengths. These samples cannot measure full spectrum occupancy. On the TV revoke pairing when finished. LAN HTTP is unencrypted.

## Five-minute author walkthrough

Open **Studio** on the paired phone. Start with Pocket Dice, choose an unused reverse-DNS ID and change the name and sides to 12. Supply author, licence, source and version. Validate and simulate OK. Use **Preview on TV** and approve the draft. Export the package, manifest, release and index. Reimport the unchanged files in **Catalogues** or send the validated draft to SD. Increment the version for edits. An independent host needs no central approval. For official inclusion use **Submission guide**, review the generated files and submit manually on GitHub with an account. Maintainer review is required.

Hybrid uses a [registered frame](https://gl0wa.github.io/flippercast-receiver/) and a separately provisioned ID. It has no public launch guarantee or local phone server. Hybrid requires explicit confirmation to switch back and a previously provisioned App ID. Never put an App ID, test serial or credentials in a package. See the [protocol](esp/PROTOCOL.md) and [external requests](https://github.com/gl0wa/flippercast-receiver#network-and-trust).

[Core](https://github.com/gl0wa/flippercast) · [Receiver](https://github.com/gl0wa/flippercast-receiver) · [SDK](https://github.com/gl0wa/flippercast-sdk) · [Apps](https://github.com/gl0wa/flippercast-apps) · [Catalogue](https://github.com/gl0wa/flippercast-catalog) · [Dice](https://github.com/gl0wa/flippercast-dice)

MIT licensed. Third-party components retain their own terms.
