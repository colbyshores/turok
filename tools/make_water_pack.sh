#!/bin/bash
# make_water_pack.sh — the build step for the water reflection cubes (fx_water 2; tools/build.sh stage 4, Makefile.3ds
# `water-pack`).
#
#   tools/make_water_pack.sh <baserom.us.v12.z64> <out/water_cubes.pak> [host-egl-binary]
#
# The PC renderer bakes one cube per water cell of every level from the given ROM (tools/water_cube_bake.py, a few
# minutes). The pack is derived from the user's ROM: a build artifact, never committed, never shipped. A missing
# input — ROM, tex3ds, numpy/Pillow, the EGL libraries — is not an error: the step says so, removes any old pack and
# exits 0, and the game reflects through the screen copy alone (variant A). A failure of the bake itself is an error.
# WATERPACK_TOP=256 bakes larger faces for high PC resolutions (the 3DS always loads 64; the PC picks 64 / 128 / 256 by
# its render height, capped by the pack). WATERPACK_LEVELS=7,10 bakes only those levels. The pack is kept until the
# ROM changes or FORCE=1.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ROM=${1:-} OUT=${2:?usage: $0 <rom> <out.pak> [host binary]} BIN=${3:-}
skip() { echo "[waterpack] NOT BUILT: $1 - water reflects the screen copy alone (no cubes)"; rm -f "$OUT"; exit 0; }
[ -f "$ROM" ] || skip "ROM $ROM not found"
if [ -s "$OUT" ] && [ "$OUT" -nt "$ROM" ] && [ "${FORCE:-0}" != 1 ]; then
	echo "[waterpack] using $OUT ($(stat -c %s "$OUT") bytes; FORCE=1 rebuilds it)"; exit 0
fi
ROM="$(cd "$(dirname "$ROM")" && pwd)/$(basename "$ROM")"
TEX3DS=${TEX3DS:-tex3ds}
if ! command -v "$TEX3DS" >/dev/null 2>&1 && [ -x "${DEVKITPRO:-/opt/devkitpro}/tools/bin/tex3ds" ]; then
	TEX3DS="${DEVKITPRO:-/opt/devkitpro}/tools/bin/tex3ds"
fi
command -v "$TEX3DS" >/dev/null 2>&1 || skip "tex3ds not found (devkitPro: dkp-pacman -S tex3ds)"
python3 -I -c 'import numpy, PIL' 2>/dev/null || skip "python3 numpy + Pillow are needed"
TMP="$(mktemp -d "${TMPDIR:-/tmp}/turok_wp.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
if [ -z "$BIN" ]; then
	echo "[waterpack] building the host binary the bake runs (GFX=egl, $TMP)..."
	# no texture packs for this throwaway binary, even when the caller exported TUROK_HD_SRC / TUROK_N64PACK
	env -u TUROK_HD_SRC TUROK_N64PACK=0 GFX=egl TUROK_OUT="$TMP/host" "$ROOT/tools/build_port.sh" >"$TMP/build.log" 2>&1 \
		|| { tail -20 "$TMP/build.log" >&2; skip "the host EGL build failed (see the EGL prerequisites in README)"; }
	BIN="$TMP/host/turok"
fi
mkdir -p "$(dirname "$OUT")"
python3 -I "$ROOT/tools/water_cube_bake.py" --bin "$BIN" --rom "$ROM" --out "$OUT" --top "${WATERPACK_TOP:-128}" \
	--tex3ds "$TEX3DS" ${WATERPACK_LEVELS:+--levels "$WATERPACK_LEVELS"} || { echo "[waterpack] FAILED: tools/water_cube_bake.py" >&2; exit 1; }
echo "[waterpack] BUILT: $OUT"
