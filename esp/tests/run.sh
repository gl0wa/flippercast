#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
flags=(-std=c++14 -Wall -Wextra -Werror -Iinclude "-I.pio/libdeps/${1:-flipper-s2}/ArduinoJson/src")
c++ "${flags[@]}" tests/hid-pad.cpp src/HidPad.cpp -o "$out/hid"
c++ "${flags[@]}" tests/ble-pad.cpp -o "$out/ble-pad"
c++ "${flags[@]}" tests/protocol.cpp -o "$out/protocol"
if [[ -d /opt/homebrew/opt/mbedtls@3 ]]; then
  flags+=(-I/opt/homebrew/opt/mbedtls@3/include -L/opt/homebrew/opt/mbedtls@3/lib)
fi
c++ "${flags[@]}" -Itests/stubs "-I.pio/libdeps/${1:-flipper-s2}/esp32-cast/src" tests/catalog.cpp src/MediaServer.cpp -lmbedcrypto -o "$out/catalog"
c++ "${flags[@]}" -Itests/stubs tests/transfer.cpp src/MediaServer.cpp -lmbedcrypto -o "$out/transfer"
c++ "${flags[@]}" tests/sd-relay.cpp -lmbedcrypto -o "$out/sd-relay"
for source in ../flipper/{client/{json,wire,transfer},vendor/sha256,launcher/{package,inbox}}.c; do
  cc -std=c17 -Wall -Wextra -Werror -c "$source" -o "$out/$(basename "$source").o"
done
c++ "${flags[@]}" -I../flipper tests/flipper-sd.cpp "$out"/*.o -lmbedcrypto -o "$out/flipper-sd"
c++ "${flags[@]}" -Itests/stubs -I../flipper tests/audio.cpp src/MediaServer.cpp "$out"/*.o -lmbedcrypto -o "$out/audio"
"$out/catalog"
"$out/audio"
"$out/audio" hybrid
"$out/flipper-sd"
"$out/sd-relay"
"$out/hid"
"$out/ble-pad"
"$out/protocol"
"$out/transfer"
python3 -m unittest discover -s tests
echo "BLE recovery, HID, UART, provisioning, passive survey, music and library transport, audio ranges, SD relay and transfer tests passed."
