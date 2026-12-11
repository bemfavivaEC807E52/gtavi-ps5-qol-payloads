#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
sdk=${PS5_PAYLOAD_SDK:?Set PS5_PAYLOAD_SDK to your PS5 Payload SDK directory}
if command -v cygpath >/dev/null; then
    sdk=$(cygpath -u "$sdk")
    export PATH="/clang64/bin:/usr/bin:$PATH"
    export LLVM_CONFIG=${LLVM_CONFIG:-/clang64/bin/llvm-config}
fi

mkdir -p "$root/build"
out="$root/build/gfx-unlock.elf"
temp="$out.new"
trap 'rm -f -- "$temp"' EXIT
"$sdk/bin/prospero-clang" -std=gnu11 -O2 -Wall -Wextra -Werror \
    -Wl,--build-id=sha1 "$root/src/gfx_unlock.c" -o "$temp"
mv -f -- "$temp" "$out"
wc -c "$out"
sha256sum "$out"
