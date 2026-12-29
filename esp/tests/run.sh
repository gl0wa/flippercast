#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
flags=(-std=c++14 -Wall -Wextra -Werror -Iinclude "-I.pio/libdeps/${1:-flipper-s2}/ArduinoJson/src")
c++ "${flags[@]}" tests/hid-pad.cpp src/HidPad.cpp -o "$out/hid"
c++ "${flags[@]}" tests/protocol.cpp -o "$out/protocol"
if [[ -d /opt/homebrew/opt/mbedtls@3 ]]; then
  flags+=(-I/opt/homebrew/opt/mbedtls@3/include -L/opt/homebrew/opt/mbedtls@3/lib)
fi
c++ "${flags[@]}" -Itests/stubs tests/transfer.cpp -lmbedcrypto -o "$out/transfer"
c++ "${flags[@]}" tests/sd-relay.cpp -lmbedcrypto -o "$out/sd-relay"
"$out/sd-relay"
"$out/hid"
"$out/protocol"
"$out/transfer"
python3 -m unittest discover -s tests
echo "HID, UART, provisioning, passive survey, media window, SD relay and transfer tests passed."
