#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build only. No USB, flashing, registration or credentials.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd -P)
out=${1:-"$here/out"}
mkdir "$out"
out=$(cd "$out" && pwd -P)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"

cc -std=c11 -Wall -Wextra -Werror "$here/test_scan.c" -o test_scan
./test_scan

platform="$(uname -m)-$(uname -s | tr '[:upper:]' '[:lower:]')"
case "$platform" in
    x86_64-linux)  digest=c044c59233f66f6efcf854affe2d5e09dbad04d68709d513bc760b1d98895853 ;;
    arm64-darwin) digest=d6c6fc35607af9aa357d549d29f230799c91b973b938ce776e55e1a8b99daea0 ;;
    *) echo "No verified FBT archive for $platform" >&2; exit 1 ;;
esac
archive=gcc-arm-none-eabi-12.3-$platform-flipper-39.tar.gz
curl --fail --silent --show-error --location --retry 3 \
    "https://update.flipperzero.one/builds/toolchain/$archive" -o "$archive"
echo "$digest  $archive" | shasum -a 256 -c -

upstream=9e810dc399e027e48ce07751df72168abbb19065
git clone --branch 1.5.1 --depth 1 https://github.com/flipperdevices/flipperzero-firmware.git upstream
cd upstream
test "$(git rev-parse HEAD)" = "$upstream"
git submodule update --init --recursive --depth 1 --jobs 4
git apply "$here/full.patch"
cp "$here/fc_scan.h" targets/f7/ble_glue/
# Offer the patched source and notices with the build. The separate radio
# binary for this ST device is already supplied in the update directory.
git ls-files -z --recurse-submodules | \
    tar -czf "$out/source.tar.gz" --exclude='lib/stm32wb_copro/firmware/*.bin' --null -T - targets/f7/ble_glue/fc_scan.h
mkdir toolchain
mv "../$archive" toolchain/
export FBT_TOOLCHAIN_PATH="$PWD" FBT_TOOLCHAIN_VERSION=39 FBT_NO_SYNC=1
export WORKFLOW_BRANCH_OR_TAG=flippercast-dev DIST_SUFFIX=fc-dev
unset FBT_NOENV FBT_ENV_ACTIVE
./fbt -j"${JOBS:-4}" DEBUG=0 COMPACT=1 FIRMWARE_ORIGIN=FlipperCast \
    COPRO_STACK_TYPE=ble_full COPRO_STACK_BIN=stm32wb5x_BLE_Stack_full_fw.bin updater_package
git diff --exit-code -- targets/f7/api_symbols.csv
cp -R dist/f7-C/f7-update-fc-dev "$out/"
cp LICENSE "$out/LICENSE-firmware"
cp lib/stm32wb_copro/firmware/LICENSE.md "$out/LICENSE-ST-radio.md"
cp lib/stm32wb_copro/wpan/LICENSE.md "$out/LICENSE-ST-wpan.md"
cp "$here"/{build.sh,full.patch,fc_scan.h,test_scan.c,verify.py} "$out/"
cp "$here/../docs/ble.md" "$out/"
{
    echo "Flipper Zero f7 experimental active BLE discovery only, no hardware verification"
    echo "FlipperCast $(git -C "$here" rev-parse HEAD)"
    echo "Flipper firmware $upstream + full.patch and fc_scan.h"
    echo "FBT $digest $archive"
    toolchain/current/bin/arm-none-eabi-gcc --version
    git submodule status --recursive
    toolchain/current/bin/arm-none-eabi-size -A build/f7-firmware-C/firmware.elf
    PYTHONPATH=scripts python3 "$here/verify.py" "$out/f7-update-fc-dev"
} | tee "$out/provenance.txt"
cd "$out"
shasum -a 256 ./*.* LICENSE-firmware f7-update-fc-dev/* | tee SHA256SUMS
