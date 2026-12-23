#!/bin/bash
# Build actor_dump (host, -m32) against the in-tree RNC and animation ADPCM decoders, as tools/hd/build_texset_dump.sh does.
# usage: tools/hd_enemies/build_actor_dump.sh <out-binary>
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${1:?usage: $0 <out-binary>}"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
cp "$ROOT/src/PR/tengine/unpack.c" "$ROOT/src/PR/tengine/huffman.c" "$ROOT/src/PR/tengine/pp.h" "$TMP/"
cp "$ROOT/tools/hd/shim/stdafx.h" "$TMP/"
gcc -m32 -O2 -w -DPLATFORM_PORT -I"$TMP" "$ROOT/tools/hd_enemies/actor_dump.c" "$TMP/unpack.c" "$TMP/huffman.c" \
	"$ROOT/port/src/turok_adpcm.c" -o "$OUT"
