# FlipperCast bridge v1

Flipper USART at 115200 baud, 8N1, 3.3 V. One compact UTF-8 JSON object
per LF (CRLF accepted), up to 511 bytes excluding LF. Ignore boot noise
and unknown events. Every object has integer `v` 1 and string `type`.
No command echo. USB supports provisioning and bridge diagnostics. The
private SD protocols below require the Flipper UART. Discovery labels,
receiver feedback and transfer events stay off USB.
The PlatformIO build disables the Cast sender's raw console diagnostics.

## Requests

```jsonl
{"v":1,"type":"status"}
{"v":1,"type":"discover"}
{"v":1,"type":"launch","index":0}
{"v":1,"type":"launch","index":0,"confirm":true}
{"v":1,"type":"input","key":"ok"}
{"v":1,"type":"scan"}
{"v":1,"type":"pair"}
{"v":1,"type":"cancel"}
{"v":1,"type":"forget"}
{"v":1,"type":"stop"}
```

Discovery emits one `tv` per video receiver and finishes with `discovered`.
Indices are zero-based, valid until the next discovery or Wi-Fi loss.
Without index, launch discovers if needed and uses the last selected TV
or a sole result on first use. Multiple TVs require explicit selection.
When `error.code` is `replace`, ask the user before sending a second
launch with `confirm:true` within six seconds. Never retry automatically.
Stop only targets an owned session. Input keys are lowercase
`up`, `down`, `left`, `right`, `ok`, `back`. Successful input is silent.

A failed Cast open reports `error.code` as `certificate` only for sender
states `Pin failed`, `No cert` and `Pin required`. Check the device and
[review enrollment](README.md#usb-setup) if verification keeps failing.
A failed or missing device proof also returns `certificate`.
All other open failures, including `TLS failed`, report `connect`.

Pair opens a 30 s BLE HID gamepad window for P2 and interrupts automatic
reconnection. Repeating Pair leaves the original deadline in place. Cancel
or timeout resumes reconnection if a saved bond exists. Forget disconnects
and removes the saved gamepad. If the controller lost its key, use Forget
before Pair. These commands leave Wi-Fi unchanged. S2 reports `no_ble`.
Scan starts one passive Wi-Fi survey.

## Example asynchronous events

```jsonl
{"v":1,"type":"status","wifi":true,"configured":true,"mode":"hybrid","cast":"connected","playing":true,"session":12345,"ble":"idle"}
{"v":1,"type":"tv","index":0,"name":"Demo TV"}
{"v":1,"type":"discovered","count":1}
{"v":1,"type":"error","code":"replace"}
{"v":1,"type":"signal","band":"wifi","ms":1234,"channels":[[1,3,-58],[6,1,-80]]}
{"v":1,"type":"pad","player":2,"connected":true,"axes":[0,0,0,0],"buttons":0}
```

Channels contain primary channel, observed AP count and strongest RSSI
in dBm. Time is device uptime in milliseconds. Axes are LX, LY, RX, RY
in -1000..1000, positive right/down. Buttons are a bit mask, A/L3=1,
B/R3=2, LB=4, RB=8. Status can include extra diagnostics.
Custom Cast namespace `urn:x-cast:org.flippercast.v1` carries input,
signal and pad events. TV feedback is untrusted data.

## USB provisioning

USB alone can store settings in NVS and reboot the bridge. Use the
[setup helper](README.md#usb-setup) and keep credentials out of logs.
The example uses a synthetic fingerprint and app ID.

```jsonl
{"v":1,"type":"provision","mode":"hybrid","ssid":"Example","password":"example-only","appId":"1234ABCD","sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"}
```

`hybrid` identifies Cast in provisioning, status and capabilities. Older
Cast provisioning frames may omit `mode`. The bridge rejects `host`, other
modes and retired commands (`local`, `mode`, `sd_get`, `sd_result`). It
ignores receiver `sd_offer` events. Unconfigured bridges report `setup`.

Use a verified TLS leaf SHA-256 (64 hex digits) for enrollment. An optional
`secondSha256` accepts a distinct second TV. Re-provisioning clears previous
enrollments. Status includes `trustedTVs` (0–2) without device identifiers.
The first verified DeviceAuth signature and matching initial pin enroll
each TV. Later handshakes require the saved device ID and signing key plus
a signature over a fresh nonce and the live TLS certificate. The initial
pin cannot override a changed key.
The bridge never falls back from a pin to unauthenticated TLS. For isolated
development only, an explicit boolean `unverified:true` in place of
`sha256` disables peer authentication.

## Flipper SD to TV

For packages and legacy sequential audio the sender waits for an `ack`
with the exact next offset after begin and each chunk. Use standard padded
base64 of 1–300 bytes per chunk. For a package, include a lowercase
SHA-256 of exact file bytes at begin.
Maximum 16 KiB. For legacy MP3, send the hash at end and allow 60 s per ACK.
Example framing for the two bytes `{}` (not a valid SDK package):

```jsonl
{"v":1,"type":"begin","kind":"package","size":2,"sha256":"44136fa355b3678a1146ad16f7e8649e94fb4fc21fe77e8310c060f61caaff8a"}
{"v":1,"type":"ack","offset":0}
{"v":1,"type":"chunk","offset":0,"data":"e30="}
{"v":1,"type":"ack","offset":2}
{"v":1,"type":"end"}
{"v":1,"type":"done"}
```

Send `{"v":1,"type":"abort"}` to discard the current transfer and close
the media endpoint. An error includes code and message. For packages, the
bridge relays Cast receiver acknowledgements. Done means transport
completion only. The receiver validates SDK compatibility separately.

```jsonl
{"v":1,"type":"signal","band":"subghz","frequency":433920000,"rssi":-87}
```

Only send a Sub-GHz sample after Flipper user consent.

### Cast SD browsing and library

The bridge reports a non-secret `status.session` number on the Flipper
UART. It is zero while disconnected. A new connection or a change of Cast
session or transport gets a fresh number in 1–2147483647. Clear consent,
open files and cached IDs when the number changes. It is neither the
Cast session ID nor an authentication credential.

Only the connected Cast receiver may send the following requests. The ESP
checks and forwards them to the launcher. Replies travel from UART back
to the TV. Both directions use compact JSON up to 500 UTF-8 bytes with
literal strings, exact field sets and no duplicate keys. Integers `seq`
and `id` are 1–65535 and `page` is 0–65535.

```jsonl
{"v":1,"type":"request","action":"music","command":"list","seq":1,"page":0}
{"v":1,"type":"music","seq":1,"status":"waiting"}
{"v":1,"type":"music","seq":1,"status":"page","page":0,"more":false,"items":[{"id":3,"title":"Test"}]}
{"v":1,"type":"request","action":"music","command":"play","seq":2,"id":3}
{"v":1,"type":"music","seq":2,"status":"playing"}
{"v":1,"type":"request","action":"music","command":"close","seq":3}
{"v":1,"type":"music","seq":3,"status":"closed"}
```

The launcher asks for sharing consent before returning titles. A page
contains at most four opaque IDs and titles of 1–64 UTF-8 bytes. Exclude
paths, double quotes, controls, bidi and invisible formatting characters.
Other four-field statuses are `denied`, `busy`, `missing`, `error` and
`unsupported`. A valid play or close ends the current audio endpoint and
discards any outstanding read. A new play uses the seekable exchange
below with a fresh URL. The legacy `player` list request remains available
for manual selection.

```jsonl
{"v":1,"type":"request","action":"library","command":"list","page":0}
{"v":1,"type":"library","status":"page","page":0,"more":false,"hashes":[]}
{"v":1,"type":"request","action":"library","command":"save","sha256":"44136fa355b3678a1146ad16f7e8649e94fb4fc21fe77e8310c060f61caaff8a"}
{"v":1,"type":"library","status":"saved","sha256":"44136fa355b3678a1146ad16f7e8649e94fb4fc21fe77e8310c060f61caaff8a"}
```

A library page holds up to five lowercase 64-digit SHA-256 values.
`remove` uses the same fields as `save`. The response is `saved`, `removed`
or `error` with that digest. The example uses a synthetic digest. The TV
checks bundled package identity and handles permissions separately.

### Seekable MP3

After approval, the launcher keeps the chosen file open (1 byte to 256 MiB).
It announces a generic title and opts in to random reads. Example using
three generated bytes at offset 262144 for the first HTTP request.

```jsonl
{"v":1,"type":"tracks","tracks":[{"id":"selected","title":"Selected MP3"}]}
{"v":1,"type":"begin","kind":"mp3","size":400123,"seek":true}
{"v":1,"type":"audio_get","offset":262144,"count":3}
{"v":1,"type":"chunk","offset":262144,"data":"YWJj","sha256":"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"}
```

The bridge sends the TV a `media` event with an HTTP URL on port 8788.
It accepts one client at a time from the selected TV IP at a fresh random
128-bit path. HEAD returns the full length without reading SD. GET returns
200 for the whole file or 206 for one byte range (`bytes=N-M`, `bytes=N-`
or `bytes=-N`). Invalid, multiple or unsatisfiable ranges return 416 with
`Content-Range: bytes */SIZE`. Headers are limited to 1536 bytes.

The ESP issues one `audio_get` at a time, only for a valid GET and only when
the 16 KiB buffer has room. The launcher seeks on the same open handle when
needed and returns exactly 1–276 requested bytes with their lowercase SHA-256.
The ESP checks offset, length and digest before sending any of those bytes.
It waits for any in-flight reply before issuing a new request on reconnect.
No path or filename crosses UART. Embedded tags remain part of the audio.

EOF ends that HTTP response. The TV can reopen the URL and seek anywhere
in the file. There is no final file digest or `end` in this mode. After
55 seconds of HTTP inactivity the URL expires. The bridge emits
`{"v":1,"type":"audio_closed"}` on idle close, or a transfer error for a
stalled stream, bad reply, missing reply (10 seconds) or session loss.
The launcher closes the file on these events, Back (abort) or its own
65-second watchdog. While waiting for the TV, the bridge sends
`{"v":1,"type":"audio_alive"}` after 30 seconds without a UART read.
This resets only the launcher watchdog. It cannot extend the HTTP deadline
or the 10-second reply deadline. Re-select the file to start a new session.

An initial `ack` at offset zero selects legacy sequential mode on older
bridges. Senders without `seek:true` also retain the legacy 16 KiB seek
window. Use generated 16–24 kbit/s test files on an isolated LAN. See
[SD transport measurements](../docs/results.md). HTTPS mixed-content
behavior remains unverified.

## TV feedback and diagnostics

Cast `ready`, `state` and `request` events return to UART. Wi-Fi scan
requests from the owned TV are rate limited. Sensitive TV requests
including gamepad pairing and forget require a serial command. S2 reports
`unavailable`. BLE states include idle, pairing, connecting, connected,
reconnecting, forgetting and failed.

The USB helper checks `status.bridge` for `flippercast` before provisioning.
A connected pad refreshes at least once per second while the main loop
is responsive. The bridge sends BLE status to the Cast receiver.
Passive scans retain up to 96 AP records temporarily for aggregation.
Failure includes the ESP-IDF driver code and error name.
