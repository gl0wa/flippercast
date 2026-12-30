# ESP board wiring and recovery

Start with the **official Flipper Wi-Fi Developer Board V1** for direct
attachment. For a breadboard, start with an S3 DevKitC and three jumpers.
The S2 has no Bluetooth. All other profiles compile the experimental BLE
gamepad host. See [Flipper BLE limits](ble.md) before choosing a controller.
All profiles use 2.4 GHz Wi-Fi.

**Identify the board before powering it.** Match its revision, module
suffix, flash, antenna and pin labels below. A USB ID or a chip probe
alone cannot tell two S3 boards apart. Flash and provision with the ESP
detached, then power down before wiring. Keep the ESP and Flipper firmwares
separate. The [USB installer](../installer/) replaces the ESP's previous
application, including the stock Wi-Fi board debugger.

## Board selection

The names match [PlatformIO](../esp/platformio.ini) and the installer.
Flash and PSRAM are nominal MB fitted to the reference variant. Firmware
may use less. All builds have a single 3 MiB app slot. Dimensions are
in mm, excluding cables, added headers and case clearances.

| Profile | Board and vendor reference | CPU | Flash / PSRAM | Footprint including antenna allowance |
| --- | --- | --- | --- | --- |
| `flipper-s2` | [Flipper V1, ESP32-S2-WROVER-N4R2](https://docs.flipper.net/zero/development/hardware/devboard-schematics) | S2 | 4 / 2 | 78.74 × 39.72 assembly drawing, plus projecting pins |
| `wroom` | [ESP32-DevKitC V4, ESP32-WROOM-32E N4](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32/esp32-devkitc/user_guide.html) | ESP32 | 4 / 0 | 48.26 × 27.94 PCB + 6.04 antenna overhang, about 54.3 × 27.94 |
| `s3-n8` | [ESP32-S3-DevKitC-1 v1.1, WROOM-1-N8](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html) | S3 | 8 / 0 | 62.74 × 25.40 PCB + about 6 antenna, allow 69 × 25.40 |
| `s3-n16r8` | [Same DevKitC-1, WROOM-1-N16R8](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html) | S3 | 16 / 8 octal | Same allowance as N8 |
| `atoms3` | [M5Stack AtomS3 C123, S3FN8](https://docs.m5stack.com/en/core/AtomS3) | S3 | 8 / 0 | 24 × 24 × 12.9, internal antenna |
| `atoms3-lite` | [M5Stack AtomS3 Lite C124, S3FN8](https://docs.m5stack.com/en/core/AtomS3%20Lite) | S3 | 8 / 0 | 24 × 24 × 9.5, internal antenna |
| `xiao-c3` | [Seeed XIAO ESP32-C3](https://wiki.seeedstudio.com/XIAO_ESP32C3_Getting_Started/) | C3 | 4 / 0 | 21 × 17.8 + external antenna |
| `xiao-s3` | [Seeed XIAO ESP32-S3 base](https://wiki.seeedstudio.com/xiao_esp32s3_getting_started/) | S3 | 8 / 8 | 21 × 17.8 + external antenna |
| `supermini-c3` | [Nologo ESP32C3 SuperMini, C3FN4](https://www.nologo.tech/en/product/esp32/esp32c3SuperMini/esp32C3SuperMini.html), DIO candidate | C3 | 4 / 0 | 22.52 × 18, on-board antenna |

ESP32 uses two Xtensa LX6 cores, S2 one LX7, S3 two LX7 (up to 240 MHz).
C3 uses one RISC-V core up to 160 MHz. Watch free internal heap during
TLS and BLE discovery, especially on C3. Extra flash cannot substitute
for RAM. The XIAO S3 inherits octal PSRAM support from the
PlatformIO board definition. Check the detected size on hardware.

The DevKit estimates combine Espressif's [V4 drawing](https://dl.espressif.com/dl/schematics/esp32_devkitc_v4_dimensions.pdf),
[S3 PCB outline](https://dl.espressif.com/dl/schematics/PCB_ESP32-S3-DevKitC-1_V1.1_20220429.pdf)
and [S3 module drawing](https://www.espressif.com/sites/default/files/documentation/esp32-s3-wroom-1_wroom-1u_datasheet_en.pdf).
Measure the actual board before making a case. Snap the supplied antenna
onto either XIAO's U.FL connector before power-up. Include space for the
actual flex antenna and cable. For example, [Seeed's A-01](https://files.seeedstudio.com/wiki/XIAO_WiFi/antenna/FPC_Antenna_2.4GHz_2.9dbi_for_XIAO_ESP32C3/res/Datasheet_2.4GHz_FPC_Antenna_2.9dbi_for_XIAO_ESP32C3.pdf)
adds a 40 × 20 flex and 80 mm lead. Keep antennas clear of metal.
Do not assume the same antenna ships in every kit.

## Minimum wiring and power

Use [Flipper Zero USART1](https://docs.flipper.net/zero/gpio-and-modules),
**115200 baud, 8N1, 3.3 V logic**, no flow control. Match printed pin
numbers. TX is an output and must feed the other device's RX. Use short
wires. Never apply 5 V or RS-232 levels to an ESP signal.

```text
Flipper Zero, in socket number order
[1 +5V  2  3  4  5  6  7  8 GND]   [9 +3V3  10  11 GND  12  13 TX  14 RX  15  16  17  18 GND]
                                                               |      |                 |
External ESP (power from its own USB)                         RX     TX                GND

Flipper 13 PB6 TX  -------------------->  ESP RX
Flipper 14 PB7 RX  <--------------------  ESP TX
Flipper 18 GND     ---------------------  ESP GND
Flipper 1 and 9    leave disconnected     ESP 5V/VBUS, 3V3 and BAT disconnected
```

- **External boards** use those three connections only. Supply regulated
  5 V through the board's USB connector. Use a short USB cable and a supply
  rated for at least 1 A as bench headroom for Wi-Fi bursts. This is a
  recommendation for supply capacity. Current draw is unmeasured. Espressif
  specifies [at least 500 mA at the C3's 3.3 V supply](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32c3/schematic-checklist.html).
  Do not parallel USB, battery, Flipper or bench rails. Wire with power
  off, establish ground first and avoid driving an unpowered board.
  For portable use replace the computer with a USB power bank. Keep the
  same three wires and run the Flipper on battery.
- **Official S2 only** seats directly across the two different-length socket
  groups. With both devices off, align pins 1 and 9 with the correct
  groups, seat fully, leave the board's USB unplugged and turn on the
  Flipper. The V1 power circuit selects between on-board and header
  supplies. Use the normal pin 9 supply with 5 V boost off. Do not copy
  this dual-rail header wiring onto another board.
- Flipper specifies up to 1.2 A on pin 9, shared with the SD supply,
  which can cycle during mounting or updates. Battery boost on pin 1 is
  off by default and rated up to 1.2 A. USB can energize pin 1. Respect
  the [5 W total and 20 mA per signal limits](https://docs.flipper.net/zero/gpio-and-modules).
  Never use a signal pin as a power source. Stop on heat or repeated resets.

## Pin map and connector drawings

Board labels below follow the linked schematics. Flipper pins 8, 11 and
18 are ground. Use 18 for the jumper arrangement. A dot in a drawing
omits unused pins. Always check the silkscreen before connecting.

| Profile | Flipper 13 TX → ESP RX | Flipper 14 RX ← ESP TX | Flipper 18 ↔ ground |
| --- | --- | --- | --- |
| `flipper-s2` | header 13 RXD0, GPIO44 | header 14 TXD0, GPIO43 | header 18 GND |
| `wroom` | J3.12 IO16, GPIO16 | J3.11 IO17, GPIO17 | J3.7 GND |
| `s3-n8` | J1.11 18, GPIO18 | J1.10 17, GPIO17 | J1.22 G |
| `s3-n16r8` | J1.11 18, GPIO18 | J1.10 17, GPIO17 | J1.22 G |
| `atoms3` | HY2.0 G1 white, GPIO1 | HY2.0 G2 yellow, GPIO2 | black GND |
| `atoms3-lite` | HY2.0 G1 white, GPIO1 | HY2.0 G2 yellow, GPIO2 | black GND |
| `xiao-c3` | D7/RX, GPIO20 | D6/TX, GPIO21 | GND |
| `xiao-s3` | D7/RX, GPIO44 | D6/TX, GPIO43 | GND |
| `supermini-c3` | 20/RX, GPIO20 | 21/TX, GPIO21 | G |

```text
Flipper V1, component side, antenna left, USB-C right
[antenna | ESP32-S2]          RESET   BOOT   [USB-C]
[1 ... 6 RTS 7 DTR 8 GND]  [9 ... 12 13 RXD0 14 TXD0 ... 18 GND]
                Direct plug. No jumper wires.

DevKitC V4 (WROOM)                 S3 DevKitC-1 N8 / N16R8
Component side, antenna up          Component side, antenna up
       [antenna]                          [antenna]
 J2   |         | J3                J1   |         | J3
  .   |         |  7 GND               . |         | .
  .   |         |  .               10 17 | TX      | .
  .   |      TX | 11 IO17          11 18 | RX      | .
  .   |      RX | 12 IO16              . |         | .
  .   |         |  .               22  G | GND     | .
       [Micro-B]                        [UART] [USB]

AtomS3 and Lite, HY2.0-4P cable in M5 color order
[black GND] [red +5V, isolate] [yellow G2 TX] [white G1 RX]

XIAO C3 / S3, component side         Nologo C3 SuperMini, component side
          [USB-C]                              [USB-C]
 D0       |     | VBUS                 5       |     | 5V
 D1       |     | GND                  6       |     | G
 D2       |     | 3V3                  7       |     | 3.3
 .        |     | .                    .       |     | .
 D6 TX    |     | D7 RX               20 RX    |     | 1
                                      21 TX    |     | 0
```

The V1 [assembly and schematic index](https://docs.flipper.net/zero/development/hardware/devboard-schematics),
[archived schematic sheets 2–4](https://github.com/UberGuidoZ/Flipper/blob/main/Wifi_DevBoard/Flipper_Zero_WI-FI_Module_V1_Schematic.PDF)
and [stock UART source](https://github.com/flipperdevices/blackmagic-esp32-s2/blob/dev/main/usb-uart.c)
resolve the direction of the TX/RX nets. Pins 6 and 7 control boot and
reset through the V1 circuitry. Leave these alone on jumper builds.

The [V4 schematic](https://dl.espressif.com/dl/schematics/esp32_devkitc_v4_sch.pdf)
and [S3 schematic](https://dl.espressif.com/dl/schematics/SCH_ESP32-S3-DevKitC-1_V1.1_20220413.pdf)
separate the USB-UART path from the pins selected here. Exclude WROVER
substitutes that reserve 16/17 for RAM. Avoid S3 octal memory pins 35–37.
The printed TX/RX near the S3 UART bridge belong to UART0.

On [AtomS3](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/472/Sch_M5_AtomS3_v1.0.pdf)
and [Lite](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/471/Sch_M5_AtomS3_v1.0.pdf)
verify continuity against the vendor cable chart, insulate red and remove
any Grove sensor or powered base. Use the external port even on the
display model. Neither profile needs the Atom JoyStick.

Seeed routes UART0 to the lower corners on the [C3](https://files.seeedstudio.com/wiki/XIAO_WiFi/Resources/XIAO_ESP32C3_v1.3_SCH_260116.pdf)
and [S3](https://files.seeedstudio.com/wiki/SeeedStudio-XIAO-ESP32S3/new-res/202003751_XIAO%20ESP32S3_v1.4_SCH_260226.pdf.pdf).
The [SuperMini pin diagram](https://www.nologo.tech/en/product/esp32/esp32c3SuperMini/esp32C3SuperMini.html)
shows the **back**. The drawing above uses the button side. The name
SuperMini covers unrelated clones. Stop if the silk, USB wiring, regulator,
antenna or chip differs. No generic clone has been validated.

## USB installation and first boot

1. Unplug the ESP from the Flipper. Use a known data cable at the port
   below. Identify the port by unplugging and reconnecting this one board.
   Enter ROM download mode and identify the port **again**. Native USB
   devices can change names. Close tools using that port.
2. Save the original firmware privately. For example, on an identified
   unprotected 4 MB board with esptool 5.1.0, use
   `python -m esptool --port "$port" read-flash 0 0x400000 "$backup"`.
   Set `port` to the verified port and `backup` to a new private file
   outside the repo. Use 0x800000 for 8 MB or 0x1000000 for 16 MB.
   Check the size and compare a second read in download mode. Backups can
   contain passwords and device-specific data. Keep them off SD and Git.
3. [Check and install the four matching images](../installer/README.md)
   with the selected profile, exact port and independently obtained
   manifest digest. Confirm the printed variant and port only if correct.
   If a probe disagrees, stop. Do not force flash or change eFuses.
4. Release BOOT, tap reset and reopen the normal console. Send
   `{"v":1,"type":"status"}` followed by LF at 115200 baud. Expect
   a v1 status event even before provisioning. Use the
   [USB-only setup request](../esp/PROTOCOL.md) for your mode in a private
   session. Disable terminal logging. Wait for reboot and check status.
5. Turn off power, connect the Flipper as above, power the pair and
   open the launcher. Check status again through the Flipper. USB success
   alone does not establish that the crossed UART works.

| Profile | Install and setup connector | Manual download mode |
| --- | --- | --- |
| `flipper-s2` | On-board USB-C, Flipper detached | Hold BOOT, press and release RESET, then release BOOT |
| `wroom` | Micro-B USB-UART bridge | Hold BOOT, tap EN, release BOOT |
| `s3-n8`, `s3-n16r8` | Native **USB** Micro-B on right in drawing, one cable only | Hold BOOT, tap RESET, release BOOT |
| `atoms3`, `atoms3-lite` | USB-C | Hold side RESET until internal green light comes on, then release. Short press to run |
| `xiao-c3`, `xiao-s3` | USB-C | Hold BOOT while connecting USB, then release. Tap RESET to run |
| `supermini-c3` | Native USB-C | Hold BOOT, tap RST, release BOOT |

BOOT selects GPIO0 on ESP32/S2/S3 and GPIO9 on C3. Use the fitted
buttons. Leave boot straps free of external loads. The WROOM console
shares UART0 with its USB bridge. Never attach a second driver there.

## Flipper SD installation assessment

**Experimental, source review only. Use USB for verified installation.**
The third-party [ESP Flasher](https://github.com/0xchocolate/flipperzero-esp-flasher/tree/1f6f801c3ebecbc4afbf6500564bf99748710e24)
uses the Flipper USART to reach the ESP **ROM UART0**. Its
[worker](https://github.com/0xchocolate/flipperzero-esp-flasher/blob/1f6f801c3ebecbc4afbf6500564bf99748710e24/esp_flasher_worker.c)
does not implement post-write verification or FlipperCast profile checks.
Its automatic boot routine also toggles GPIOs and 5 V. Use manual boot.
This is separate from installing FlipperCast app packages on SD.

- **Official V1 S2** is the direct-plug candidate. Verify the bundle on a
  computer first. Copy just its four binaries to
  `/ext/apps_data/esp_flasher/` on the Flipper SD and check the copied
  hashes. Use an ESP Flasher FAP built for the installed firmware API.
  Close the launcher, seat the board as above and manually enter download
  mode. Under **Flash ESP**, check all four selections against the table
  below. Leave NVS, Firmware B, custom slots and turbo off. Only proceed
  if all addresses match. Keep power stable, then reset and check status.
- **Both XIAOs and the reference SuperMini** expose UART0 on the runtime
  pins, so manual download via the three wires is plausible. Board-specific
  power, reset and serial handling need bench validation. Use USB meanwhile.
- **WROOM, both S3 DevKits and both Atoms** use a different runtime UART.
  Their normal jumpers cannot program the ROM. Do not parallel a USB-UART
  transmitter or rewire a Grove connector for flashing. Use USB.

| ESP Flasher slot | Image | S2 / classic ESP32 | S3 / C3 |
| --- | --- | --- | --- |
| Bootloader | `bootloader.bin` | 0x1000 | 0x0000 |
| Part Table | `partitions.bin` | 0x8000 | 0x8000 |
| boot_app0 | `boot_app0.bin` | 0xe000 | 0xe000 |
| Firmware A | `firmware.bin` | 0x10000 | 0x10000 |

The [address definitions](https://github.com/0xchocolate/flipperzero-esp-flasher/blob/1f6f801c3ebecbc4afbf6500564bf99748710e24/esp_flasher_worker.h)
and [selection code](https://github.com/0xchocolate/flipperzero-esp-flasher/blob/1f6f801c3ebecbc4afbf6500564bf99748710e24/scenes/esp_flasher_scene_browse.c)
default to 0x1000. The S3 setting selects zero. Do not infer the C3 offset
from the setting name. If the correct address cannot be confirmed, stop.

## Recovery

- **Interrupted write or boot loop** — Detach the board and all peripherals.
  Enter ROM download mode with its buttons. Identify the current USB port
  again and reinstall the previous verified four-file bundle for that
  profile. Recheck status after a manual reset. No automatic A/B fallback.
- **Return the official S2 to debugger service** — With only the detached
  Wi-Fi board connected in download mode, follow [Flipper's developer
  board recovery procedure](https://github.com/flipperdevices/flipperzero-firmware/blob/dev/documentation/devboard/Firmware%20update%20on%20Developer%20Board.md).
  In a separate environment with uFBT installed, run
  `python3 -m ufbt devboard_flash`. This reinstalls the vendor debugger.
  Keep the backup for prior settings. For other boards use the
  vendor's original firmware and exact revision-specific instructions.
- **No port or sync** — Check for a charge-only cable, wrong S3 socket,
  missing USB-UART driver, open monitor, loose ground or held strap.
  If S3 native USB is unavailable, the DevKit's UART connector can be
  used alone for ROM recovery. Return to native USB for setup.
- **Status works only over USB** — Check the table from the component
  side. Test ground and continuity unpowered. Close USB-UART Bridge,
  ESP Flasher and competing serial apps. Use pins 13/14, not 15/16.
  Ignore boot text and send a fresh LF-terminated status request.
- **Resets under load** — Stop and check rail voltage, cable drop, SD
  power cycling and backfeed. Never add a second positive supply to
  compensate. Check antenna seating before retrying Wi-Fi. For discovery,
  use the same LAN without client isolation and allow local multicast.
- **Wrong chip, size or digest** — Re-identify the module and download
  the correct build from a trusted run. A larger flash chip is still a
  mismatch. Never edit the manifest to get past verification.

## Evidence and limits

Local offline packaging and image validation passed for all nine profiles.
The table records the physical evidence for this installer and wiring
guide. U means untested or unmeasured, N/A means unavailable on the ESP.
The USB column includes write, readback and boot. The TV column requires
Wi-Fi, Cast TLS and session recovery. SD means both catalogue installation
and audio playback.

| Profile | USB | Flipper UART | SD flash | TV | SD | BLE coexistence | Peak RAM / current |
| --- | --- | --- | --- | --- | --- | --- | --- |
| flipper-s2 | Pass | Pass | U | Launch blocked | Install pass, audio transport only | N/A | [Heap samples](results.md), current U |
| wroom | U | U | N/A¹ | U | U | U | U |
| s3-n8 | U | U | N/A¹ | U | U | U | U |
| s3-n16r8 | U | U | N/A¹ | U | U | U | U |
| atoms3 | U | U | N/A¹ | U | U | U | U |
| atoms3-lite | U | U | N/A¹ | U | U | U | U |
| xiao-c3 | U | U | U | U | U | U | U |
| xiao-s3 | U | U | U | U | U | U | U |
| supermini-c3 | U | U | U | U | U | U | U |

¹ ROM download is unavailable over the runtime jumper arrangement.

For each bench run record board revision, commit, artifact digest and
firmware versions. Confirm cold start, crossed UART, disconnect/reconnect,
catalogue install from SD, playback and controls with BLE paired where
available. Measure minimum free heap, largest free block, PSRAM use,
supply voltage and peak current during the same workload. Repeat on
battery and test recovery. Publish aggregate results only. Prior AtomCast
tests do not establish FlipperCast compatibility. No smallest working
baseline or full-feature board has been established by these checks.
