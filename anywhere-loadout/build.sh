#!/bin/bash
set -euo pipefail

export PATH="/clang64/bin:/usr/bin:$PATH"
export LLVM_CONFIG="${LLVM_CONFIG:-/clang64/bin/llvm-config}"

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SDK="${PS5_PAYLOAD_SDK:?Set PS5_PAYLOAD_SDK to your ps5-payload-sdk directory}"
BUILD_DIR="$HERE/build"
mkdir -p "$BUILD_DIR"

echo "[1/1] Building anywhere-outfit.elf via prospero-clang..."
"$SDK/bin/prospero-clang" -O2 -Wall -Wextra -Werror "$HERE/src/anywhere_outfit.c" -o "$BUILD_DIR/anywhere-outfit.elf"

ELF_LEN="$(stat -c %s "$BUILD_DIR/anywhere-outfit.elf")"
ELF_SHA="$(sha256sum "$BUILD_DIR/anywhere-outfit.elf" | awk '{print $1}')"
echo "      Output: $BUILD_DIR/anywhere-outfit.elf (${ELF_LEN} bytes)"
echo "      SHA256: ${ELF_SHA}"
