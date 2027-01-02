#!/usr/bin/env bash
set -euo pipefail
caller_dir=$PWD
cd "$(dirname "$0")"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -fno-omit-frame-pointer \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Itests tests/test.c tests/store.c launcher/store.c client/{json,wire,transfer}.c vendor/sha256.c launcher/{package,request,guide}.c legacy/inbox.c -o "$work/test"
"$work/test"
"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -fno-omit-frame-pointer \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Itests/session -Itests tests/session/test.c client/{json,wire,transfer}.c vendor/sha256.c \
    launcher/{bookmarks,package,request,guide}.c -o "$work/launcher"
"$work/launcher"
python3 tests/packages.py "$work/test"
if [ "${1:-}" = --packages ]; then
    shift
    if [ "$#" -eq 0 ]; then echo "Expected at least one package path" >&2; exit 2; fi
    cd "$caller_dir"
    for package in "$@"; do
        echo "Checking $package"
        "$work/test" "$package"
    done
elif [ "$#" -gt 0 ]; then
    "$work/test" "$@"
fi
