#!/bin/bash
# make_german_pack.sh - the build step for german.pak (`german 1` in turok.cfg; port/include/turok_german.h).
#
#   tools/german/make_german_pack.sh <robotsde.kpf> <baserom.us.v12.z64> <out/german.pak>
#   tools/german/make_german_pack.sh --blocks <baserom.us.v12.z64> <dir>      only the unpacked cart blocks (the test's input)
#
# robotsde.kpf is a mod for the 2015 remaster that holds the German cart's robots and sounds; you supply it. The pack is made of
# mod and ROM data: a build artifact, never committed. A missing input is not an error: the step says so, removes an old pack and
# exits 0, and the game has no "german version" row. A failure of the build itself is an error.
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$(cd "$HERE/../.." && pwd)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
blocks() {	# rom outdir: the cart's blocks, unpacked by the engine's own RNC decoder (-m32, as tools/hd/build_texset_dump.sh)
	mkdir -p "$TMP/src" "$2"
	cp "$ROOT/src/PR/tengine/unpack.c" "$ROOT/src/PR/tengine/huffman.c" "$ROOT/src/PR/tengine/pp.h" \
		"$ROOT/tools/hd/shim/stdafx.h" "$TMP/src/"
	gcc -m32 -O2 -w -DPLATFORM_PORT -I"$TMP/src" "$HERE/cart_blocks.c" "$TMP/src/unpack.c" "$TMP/src/huffman.c" -o "$TMP/cart_blocks"
	"$TMP/cart_blocks" "$1" "$2"
}
if [ "${1:-}" = --blocks ]; then blocks "$2" "$3"; exit 0; fi
KPF=${1:-} ROM=${2:-} OUT=${3:?usage: $0 <robotsde.kpf> <rom> <out/german.pak>}
skip() { echo "[german] NOT BUILT: $1 - the game has no german version"; rm -f "$OUT"; exit 0; }
[ -f "$KPF" ] || skip "robotsde.kpf not found (${KPF:-TUROK_GERMAN_SRC is not set})"
[ -f "$ROM" ] || skip "ROM ${ROM:-} not found"
python3 -c 'import numpy, PIL' 2> /dev/null || skip "python3 numpy + Pillow are needed"
blocks "$ROM" "$TMP/blocks"
gcc -O2 -w "$ROOT/tools/mkvoicepack.c" -o "$TMP/mkvoicepack" -lm
mkdir -p "$(dirname "$OUT")"
PYTHONDONTWRITEBYTECODE=1 python3 "$HERE/make_german_pack.py" "$KPF" "$TMP/blocks" "$TMP/mkvoicepack" "$OUT.tmp"
mv -f "$OUT.tmp" "$OUT"
