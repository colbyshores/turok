#!/bin/bash
# make_hd_pack.sh — the build step for the optional HD texture pack (Makefile.3ds, tools/build_port.sh).
#
#   tools/hd/make_hd_pack.sh <iddqd.zip|.kpf|dir> <baserom.us.v12.z64> <out/hd_textures.pak>
#
# The archive is third-party and never in the repo (TUROK_HD_SRC points at it). A missing input — archive,
# ROM, tex3ds, Python's numpy/Pillow — is not an error: the step says so, removes any old pack and exits 0,
# and the build has no HD set (the menu row names the n64 set it draws and does nothing). A failure of the pack
# tool itself is an error: a requested pack must not silently go missing from a release.
# Encodes are cached by content in $TUROK_HD_CACHE (default ~/.cache/turok_hd): tex3ds -q high takes
# 10-70 s per 512 texture, a cached rebuild about half a minute.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SRC=${1:-} ROM=${2:-} OUT=${3:?usage: $0 <archive> <rom> <out.pak>}
skip() { echo "[hdpack] NOT BUILT: $1 - this build has the N64 textures only"; rm -f "$OUT"; exit 0; }
[ -n "$SRC" ] || skip "TUROK_HD_SRC is not set"
[ -e "$SRC" ] || skip "TUROK_HD_SRC=$SRC not found"
[ -f "$ROM" ] || skip "ROM $ROM not found (every texture is checked against it)"
# tex3ds: $TEX3DS, else on PATH, else devkitPro's tools/bin (not on PATH in a shell that skipped devkit-env.sh).
TEX3DS=${TEX3DS:-tex3ds}
if ! command -v "$TEX3DS" >/dev/null 2>&1 && [ -x "${DEVKITPRO:-/opt/devkitpro}/tools/bin/tex3ds" ]; then
	TEX3DS="${DEVKITPRO:-/opt/devkitpro}/tools/bin/tex3ds"
fi
command -v "$TEX3DS" >/dev/null 2>&1 || skip "tex3ds not found (devkitPro: dkp-pacman -S tex3ds)"
python3 -I -c 'import numpy, PIL' 2>/dev/null || skip "python3 numpy + Pillow are needed"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP/n64" "$(dirname "$OUT")"
"$ROOT/tools/hd/build_texset_dump.sh" "$TMP/texset_dump" || { echo "[hdpack] FAILED: texset_dump build" >&2; exit 1; }
"$TMP/texset_dump" "$ROM" "$TMP/n64" || { echo "[hdpack] FAILED: decoding the N64 textures" >&2; exit 1; }
python3 -I "$ROOT/tools/hd/build_hd_pack.py" --hd "$SRC" --map "$ROOT/tools/hd/hd_map.tsv" --n64 "$TMP/n64" \
	--out "$OUT" --tex3ds "$TEX3DS" --cache "${TUROK_HD_CACHE:-$HOME/.cache/turok_hd}" \
	|| { echo "[hdpack] FAILED: tools/hd/build_hd_pack.py" >&2; exit 1; }
echo "[hdpack] BUILT: $OUT"
