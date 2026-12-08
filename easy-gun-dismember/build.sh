#!/bin/bash
set -euo pipefail

export PATH="/clang64/bin:/usr/bin:$PATH"

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$HERE/build"
mkdir -p "$BUILD_DIR"

echo "[1/3] Assembling & linking src/easy_gun_dismember.S..."
clang --target=x86_64-pc-linux-gnu -c "$HERE/src/easy_gun_dismember.S" -o "$BUILD_DIR/easy_gun_dismember.o"
lld -flavor gnu -m elf_x86_64 -T "$HERE/src/easy_gun_dismember.ld" "$BUILD_DIR/easy_gun_dismember.o" -o "$BUILD_DIR/easy_gun_dismember.elf"

echo "[2/3] Disassembling & running static XOM audit..."
llvm-objdump -d --x86-asm-syntax=intel "$BUILD_DIR/easy_gun_dismember.elf" > "$BUILD_DIR/easy_gun_dismember.disasm.txt"

echo "[3/3] Verifying cheat JSON bytes against freshly linked ELF..."
python3 "$HERE/scripts/verify_xom.py" --linked-elf "$BUILD_DIR/easy_gun_dismember.elf" --disasm "$BUILD_DIR/easy_gun_dismember.disasm.txt"

JSON_PATH="$HERE/cheats/PPSA38500_01.002.001_easy-gun-dismember.json"
echo "      Verified: $JSON_PATH ($(stat -c %s "$JSON_PATH") bytes)"
echo "      SHA256:   $(sha256sum "$JSON_PATH" | awk '{print $1}')"
