#!/bin/bash
# turok_rnc — standalone RNC (Rob Northen ProPack) decompressor for the Turok N64 ROM.
# Reuses the in-tree decoder (src/PR/tengine/unpack.c + huffman.c) to extract + decompress
# any RNC block by ROM offset. Built to recover the game CODE SEGMENT for Ghidra RE.
#   ./build.sh && ./rnc_extract <rom.z64> <hexoffset> <out.bin>
# The code segment lives at ROM 0x783690 (RNC method 1, unpacked 1,015,408 bytes -> RAM 0x80000400).
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
TENGINE="$HERE/../../src/PR/tengine"
sed -e 's|#include "stdafx.h"|#include "rnc_pp.h"|' -e 's|#include "pp.h"||' "$TENGINE/unpack.c"  > "$HERE/unpack.c"
sed -e 's|#include "stdafx.h"|#include "rnc_pp.h"|' -e 's|#include "pp.h"||' "$TENGINE/huffman.c" > "$HERE/huffman.c"
gcc -O2 -m32 -DPLATFORM_PORT -o "$HERE/rnc_extract" "$HERE/main.c" "$HERE/unpack.c" "$HERE/huffman.c"
echo "built $HERE/rnc_extract"
