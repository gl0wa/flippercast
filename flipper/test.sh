#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -fno-omit-frame-pointer \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Itests tests/test.c tests/store.c launcher/store.c client/{json,wire,transfer}.c vendor/sha256.c launcher/{package,request,inbox}.c -o "$work/test"
"$work/test"
python3 tests/packages.py "$work/test"
if [ "$#" -gt 0 ]; then "$work/test" "$@"; fi
