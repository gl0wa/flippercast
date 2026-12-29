# BLE controller hosting on Flipper Zero

**Use Flipper buttons on every board.** For external pads, target Android TV input in offline mode or a BLE-capable ESP bridge in hybrid mode. The official ESP32-S2 Wi-Fi Developer Board has no Bluetooth. Its attached Flipper cannot host a BLE gamepad on any of the unmodified firmware builds below. Bluetooth Classic HID requires a different host.

## Compatibility decision

This table covers native controller hosting. The portable launcher should target the official stable SDK and use public input, storage and UART APIs. Build and test separate FAPs for other API majors. Even equal major numbers do not establish that the referenced symbols exist or behave identically on forks.

| Firmware and pinned source | API | Default radio and GAP role | Evidence and policy |
|---|---|---|---|
| [Official 1.5.1](https://github.com/flipperdevices/flipperzero-firmware/tree/9e810dc399e027e48ce07751df72168abbb19065) | 88.2 | Light, peripheral | Source checked. Portable FAP baseline |
| [Momentum mntm-011](https://github.com/Next-Flip/Momentum-Firmware/tree/2a5679dd09f09c7b21a6a76c3bd953aae0d6b2a5) | 86.0 | Light, peripheral | Coordinator observed this firmware booted. Source matches the reported API and radio. Separate SDK required |
| [Momentum mntm-012](https://github.com/Next-Flip/Momentum-Firmware/tree/e1784e7418d8b074e971983ceb6fef0f37e52ae4) | 87.1 | Light, peripheral | Source checked, best effort |
| [Unleashed unlshd-098](https://github.com/DarkFlippers/unleashed-firmware/tree/61c2ebf14d177128529fa8a1721f0302863a965e) | 88.39 | Light, peripheral | Source checked, best effort |
| [Unleashed development](https://github.com/DarkFlippers/unleashed-firmware/tree/86f26d2fff1981d6ad8f2db30cb7f473d46ecd6c) | 88.44 | Light, peripheral | Source checked, best effort |
| FlipperCast experiment on 1.5.1 | 88.2 | Full, central + peripheral | Built locally and in public CI, parser tested. Boot, discovery and profile restoration unverified. No gamepad support claim |

The coordinator reported stack type 3, version 1.20.0, SRAM2a 14 KiB, SRAM2b 19 KiB and flash 116 KiB on mntm-011. These numbers describe the radio stack. They do not measure free application memory. [Type 3 maps to BLE Light](https://github.com/flipperdevices/flipperzero-firmware/blob/9e810dc399e027e48ce07751df72168abbb19065/scripts/flipper/assets/coprobin.py#L9-L16). All audited trees select it in `fbt_options.py` and pin [the same ST package](https://github.com/flipperdevices/stm32wb_copro/tree/133182d5583e998bb263cd947105be4df9c29cb3). ST specifies [peripheral and GATT server only for Light](https://github.com/flipperdevices/stm32wb_copro/blob/133182d5583e998bb263cd947105be4df9c29cb3/firmware/Release_Notes.html#L110-L129) and [central, GATT client and LE security for Full](https://github.com/flipperdevices/stm32wb_copro/blob/133182d5583e998bb263cd947105be4df9c29cb3/firmware/Release_Notes.html#L53-L75).

In each tree, [GAP initialization](https://github.com/flipperdevices/flipperzero-firmware/blob/9e810dc399e027e48ce07751df72168abbb19065/targets/f7/ble_glue/gap.c#L353-L366) requests only the peripheral role. In [the FAP export table](https://github.com/flipperdevices/flipperzero-firmware/blob/9e810dc399e027e48ce07751df72168abbb19065/targets/f7/api_symbols.csv), the enabled profile and event hooks include `bt_profile_start`, `bt_profile_restore_default` and `ble_event_dispatcher_register_svc_handler`. There are no enabled `aci_gap_*`, `aci_gatt_*` or `hci_le_*` calls for central discovery, connection or GATT reads/subscriptions. HID peripheral mode sends local keyboard or mouse events to another host. Replacing just the radio image would still leave these CPU1 limitations.

### Blue++ audit

[Blue++ 39886dea](https://github.com/andydixon/flipper-bluepp/tree/39886deae6413278be009cd85eb6bd089494058a) declares [GPL-3.0-or-later](https://github.com/andydixon/flipper-bluepp/blob/39886deae6413278be009cd85eb6bd089494058a/README.md#license). Its [build script](https://github.com/andydixon/flipper-bluepp/blob/39886deae6413278be009cd85eb6bd089494058a/build.sh) targets 1.4.3 by default, broadens GAP roles, exports ST commands and by default exposes flash internals and removes region restrictions. It skips nine CPU2 option-byte comparisons. We reviewed it as a reference only. We did not run the script or reuse its code.

[Its central layer](https://github.com/andydixon/flipper-bluepp/blob/39886deae6413278be009cd85eb6bd089494058a/libble/ble_central.c) covers observation, connections, GATT discovery and notifications. [Its HID host](https://github.com/andydixon/flipper-bluepp/blob/39886deae6413278be009cd85eb6bd089494058a/ble_hid_host/ble_hid_host.c) looks up service 0x1812 and handles keyboard and mouse data with a 32-byte notification buffer. This supplies no evidence of Stadia pairing, gamepad Report Map decoding, bond persistence or reconnect.

## Build the isolated diagnostic

Use a clean checkout on Linux x86-64 or macOS arm64 with Git, Bash, curl, shasum, tar, Python 3 and a host C compiler. Read the vendor terms below first. From the repository root, run

```sh
firmware/build.sh
(cd firmware/out && shasum -a 256 -c SHA256SUMS)
```

The script takes an optional new output directory and refuses to overwrite an existing one. It runs host parser tests, verifies the FBT 39 archive by platform-specific SHA-256, checks the upstream 1.5.1 commit and fetches its pinned submodules. It builds the compact f7 update using Arm GCC 12.3, retaining the upstream commit date and marking the build modified. It does not use a connected device. The [public workflow](https://github.com/gl0wa/flippercast/actions/workflows/firmware.yml) runs the same command with read-only permissions. Each successful run provides the update directory, corresponding patched source archive, recipe, notices, provenance and SHA-256 sums. Verify the commit and workflow run before trusting hashes. Actions downloads may require sign-in and expire under repository retention settings.

### Verified build at 490ccf2

[Linux CI run 52635348953](https://github.com/gl0wa/flippercast/actions/runs/52635348953) passed. The downloaded [experimental artifact](https://github.com/gl0wa/flippercast/actions/runs/52635348953/artifacts/18192134966) matched ZIP SHA-256 `47e3349ecd44e38a84fb1f2cee06e616668850257b3545a8bc9b45202a1bbb87` and all 17 packaged checksums. The CPU1 image was 772,292 bytes. Its packaged DFU SHA-256 was `f439d0981560500426a93236a0b50a885f05bb92ada4030b525b375af3c3cd20`. These hashes apply only to that run. Use the complete CI package for a coordinated hardware test.

Two clean arm64 macOS builds produced identical firmware, updater, radio, splash and update manifest files. The compressed resources differed. Comparing their contents found changed `.gnu_debuglink` sections in 77 bundled apps/plugins, further differences in upstream `cli_nfc.fal`, and the resulting resource manifest change. The Linux build used four more bytes in CPU1 `.rodata` than macOS and produced different firmware and updater hashes. The radio SHA-256 matched across all builds. This recipe pins inputs and verifies the resulting layout. The complete package is not byte-reproducible.

Local checks also passed under AddressSanitizer and UndefinedBehaviorSanitizer for the report parser. The verifier rejected eight individually corrupted test copies covering radio, loader, DFU, target, radio version, option-byte reference and both masks.

The [patch](../firmware/full.patch) keeps the public SDK unchanged. It requests central alongside peripheral on Full, disables the unsupported extended advertising and channel selection #2 flags for this stack, and adds a bounded active discovery command. No extra FAP privileges or region changes are included. The [parser](../firmware/fc_scan.h) handles legacy advertising reports. Host tests cover a multi-report event, all truncations of that event, oversized reports and malformed field lengths.

### Memory and updater checks

[ST's 1 MiB address table](https://github.com/flipperdevices/stm32wb_copro/blob/133182d5583e998bb263cd947105be4df9c29cb3/firmware/Release_Notes.html#L715-L729) agrees with both signed image footers.

| BLE 1.20.0 | Type | Flash start | Radio pages | Footer SRAM2a / 2b offsets |
|---|---|---|---|---|
| Light | 3 | 0x080D7000 | 29 × 4 KiB | 18 / 11 KiB |
| Full | 1 | 0x080CE000 | 38 × 4 KiB | 10 / 15 KiB |

Full takes nine additional flash pages. In the local build the CPU1 image used 189 pages, leaving 17 complete pages (68 KiB) below Full. The ELF showed 624 bytes of initialized data, 4,744 bytes of BSS and 4,984 bytes of SRAM2a including aligned mailbox storage. The Full layout therefore leaves 5,256 bytes in SRAM2a after mailboxes. The [upstream memory allocator](https://github.com/flipperdevices/flipperzero-firmware/blob/9e810dc399e027e48ce07751df72168abbb19065/targets/f7/furi_hal/furi_hal_memory.c#L35-L60) conservatively subtracts 2 KiB for SRAM2b offsets above 11 KiB, leaving 13 KiB in this configuration. These are static estimates. Measure runtime heap, stack high-water marks and UART pressure on hardware.

The [standard updater](https://github.com/flipperdevices/flipperzero-firmware/blob/9e810dc399e027e48ce07751df72168abbb19065/applications/system/updater/util/update_task_worker_flasher.c#L320-L348) handles radio changes before validating option bytes. Stock expects Light. We change only the read-only expectations for SFSA, SBRV, SBRSA and SNBRSA using the Full layout. [Verification](../firmware/verify.py) reconstructs those expectations from stock and the pinned image, checks both masks unchanged, and checks radio SHA-256, target, type, CRCs, DFU payload and flash bounds. The device's post-install values remain unverified. Never bypass a failed comparison or write option bytes manually.

### Hardware gate

Only the hardware coordinator should consider the complete `f7-update-fc-dev` bundle, after private backup, known-good return bundle and [DFU recovery](https://docs.flipper.net/zero/basics/firmware-update/firmware-recovery) readiness checks. This changes persistent radio firmware and may affect internal data and pairing. Do not mix updater components, install a standalone DFU or use the radio image alone. Use a complete matching stock or original Momentum update with Light for return. No restore was performed in this build task.

1. Check `device_info` for f7, Full type 1, 1.20.0 and API 88.2. Confirm ordinary phone Bluetooth, disconnect the phone and keep other BLE apps closed.
2. In the USB CLI run `bt fc_scan` with a known BLE pad advertising nearby. Active scanning transmits scan requests. The command pauses advertising, requests general discovery with duplicate filtering and waits up to 12 seconds for completion. Try Ctrl+C too. It requests restoration of the default profile on exit. Verify the original advertising setting and phone reconnect separately.
3. Record only the start code, completion flag and status, report counts, HID hints and restore result. HID counts refer to reports advertising 0x1812 in 16-bit UUID lists. A pad may omit this UUID. Counts do not identify unique devices or establish a usable connection.
4. Before claiming HID over GATT (HOGP), implement explicit peer confirmation, connection and security events isolated from the phone profile, bond storage and forget, service discovery, bounded Report Map (0x2A4B) decoding, Report Reference (0x2908) association and notification subscription (0x2902) for input Reports (0x2A4D). Test actual controls, cancellation, timeout, power-cycle reconnect, normal Bluetooth recovery and simultaneous UART traffic. None of these host operations is implemented by this probe.

### Redistribution

The Flipper firmware carries [GPLv3](https://github.com/flipperdevices/flipperzero-firmware/blob/9e810dc399e027e48ce07751df72168abbb19065/LICENSE). The changes and build files under `firmware/` are GPL-3.0-or-later, separate from the portable MIT project. Upstream components retain their own licenses. ST's [radio binary](https://github.com/flipperdevices/stm32wb_copro/blob/133182d5583e998bb263cd947105be4df9c29cb3/firmware/LICENSE.md) and [WPAN middleware](https://github.com/flipperdevices/stm32wb_copro/blob/133182d5583e998bb263cd947105be4df9c29cb3/wpan/LICENSE.md) carry SLA0044 terms restricting use to ST devices and prohibiting relicensing under open-source terms. The radio is a separate proprietary vendor payload. Keep corresponding source and notices with any redistribution and review vendor terms before repackaging.
