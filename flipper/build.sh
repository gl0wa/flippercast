#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
case "${1:-}" in
  stock)
    sdk=https://update.flipperzero.one/builds/firmware/1.5.1/flipper-z-f7-sdk-1.5.1.zip
    digest=dfde39df32ba8a9789b26afc1d702579ad8399a1c285770637cfe3287b2e2ffe
    api=88.2 ;;
  mntm-011)
    sdk=https://github.com/Next-Flip/Momentum-Firmware/releases/download/mntm-011/flipper-z-f7-sdk-mntm-011.zip
    digest=8358d2204da2a9f21bc69298b6bfb4bd36d71d476bc08f247550d824a20aa016
    api=86.0 ;;
  *) echo "usage: $0 stock|mntm-011" >&2; exit 2 ;;
esac
platform="$(uname -m)-$(uname -s | tr '[:upper:]' '[:lower:]')"
case "$platform" in
  x86_64-linux) toolhash=c044c59233f66f6efcf854affe2d5e09dbad04d68709d513bc760b1d98895853 ;;
  arm64-darwin) toolhash=d6c6fc35607af9aa357d549d29f230799c91b973b938ce776e55e1a8b99daea0 ;;
  *) echo "No verified FBT archive for $platform" >&2; exit 1 ;;
esac
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export UFBT_HOME="$work/ufbt" FBT_TOOLCHAIN_PATH="$work/ufbt" FBT_TOOLCHAIN_VERSION=39
unset FBT_NOENV FBT_ENV_ACTIVE
python3 -m venv "$work/venv"
export PATH="$work/venv/bin:$PATH"
python3 -m pip install --only-binary=:all: --require-hashes -r requirements.txt
curl -fsSL --retry 3 "$sdk" -o "$work/sdk.zip"
echo "$digest  $work/sdk.zip" | shasum -a 256 -c -
ufbt update --hw-target f7 --local "$work/sdk.zip"
archive="gcc-arm-none-eabi-12.3-$platform-flipper-39.tar.gz"
mkdir -p "$UFBT_HOME/toolchain"
curl -fsSL --retry 3 "https://update.flipperzero.one/builds/toolchain/$archive" -o "$UFBT_HOME/toolchain/$archive"
echo "$toolhash  $UFBT_HOME/toolchain/$archive" | shasum -a 256 -c -
ufbt 2>&1 | tee "$work/build.log"
test "$(grep -Fc "Target: 7, API: $api" "$work/build.log")" -eq 2
if grep -Ei 'unresolved|missing imports|unknown symbol' "$work/build.log"; then exit 1; fi
out=dist/$1
mkdir -p "$out"
cp dist/flippercast.fap dist/show_on_tv.fap ../LICENSE README.md "$out/"
cp vendor/README.md "$out/SHA256-NOTICE.md"
{
  echo "FlipperCast $(git rev-parse HEAD) for Flipper Zero f7 $1 API $api"
  echo "$digest  $sdk"
  echo "$toolhash  $archive"
  python3 -m pip freeze
  "$UFBT_HOME/toolchain/current/bin/arm-none-eabi-gcc" --version
  "$UFBT_HOME/toolchain/current/bin/arm-none-eabi-size" dist/debug/{flippercast,show_on_tv}_d.elf
} | tee "$out/provenance.txt"
cd "$out"
shasum -a 256 flippercast.fap show_on_tv.fap LICENSE *.md provenance.txt | tee SHA256SUMS
shasum -a 256 -c SHA256SUMS
