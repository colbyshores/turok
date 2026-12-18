#!/bin/bash
# Build tools/hd/texset_dump (host, -m32) against the in-tree RNC decoder.
# unpack.c/huffman.c include "stdafx.h" by quote, which always resolves next to them and drags in
# the engine; they are copied beside the tool's 4-line shim instead (no edits to game source).
# usage: tools/hd/build_texset_dump.sh <out-binary>
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${1:?usage: $0 <out-binary>}"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
cp "$ROOT/src/PR/tengine/unpack.c" "$ROOT/src/PR/tengine/huffman.c" "$ROOT/src/PR/tengine/pp.h" "$TMP/"
cp "$ROOT/tools/hd/shim/stdafx.h" "$TMP/"
gcc -m32 -O2 -w -DPLATFORM_PORT -I"$TMP" "$ROOT/tools/hd/texset_dump.c" "$TMP/unpack.c" "$TMP/huffman.c" -o "$OUT"
