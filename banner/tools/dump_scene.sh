#!/bin/bash
# Dump the zoom-to-logo shot (warp 32003) from the PC port: the scene the engine draws, per render
# frame (TUROK_BANNER_DUMP), and a PNG of every render frame (TUROK_CAPTURE_ALL), 4:3 640x480.
#   banner/tools/dump_scene.sh <out-dir> [binary]
# Build the binary first:  TUROK_OUT=/tmp/turok_bnr GFX=egl tools/build_port.sh release
set -u
OUT=${1:?out dir}; BIN=${2:-/tmp/turok_bnr/turok}
ROOT=$(cd "$(dirname "$0")/../.." && pwd -P)
rm -rf "$OUT"; mkdir -p "$OUT/cap"
cd "$(dirname "$BIN")"
env -u DISPLAY TUROK_CARTDATA="$ROOT/src/PR/cartdata.dat" TUROK_ROM="$ROOT/baserom.us.v12.z64" \
    TUROK_WIN_W=${TUROK_WIN_W:-640} TUROK_WIN_H=${TUROK_WIN_H:-480} TUROK_FPS=0 TUROK_TICK_FPS=0 \
    TUROK_PAK="$OUT/p.pak" TUROK_WARP=32003 TUROK_MAX_FRAMES=${FRAMES:-90} \
    TUROK_BANNER_DUMP="$OUT" TUROK_CAPTURE_ALL="$OUT/cap" TUROK_FRONTENDLOG=1 \
    timeout 300 "$BIN" > "$OUT/log.txt" 2>&1
echo "rc=$? frames=$(ls "$OUT"/frame_*.bin | wc -l) caps=$(ls "$OUT"/cap | wc -l)"
