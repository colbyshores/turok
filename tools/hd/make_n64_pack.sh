#!/bin/bash
# make_n64_pack.sh — the build step for the optional baked N64 texture pack (Makefile.3ds, tools/build_port.sh).
#
#   tools/hd/make_n64_pack.sh <baserom.us.v12.z64> <out/n64_textures.pak> [report.tsv]
#
# Every cart texture, pre-converted for the 3DS GPU from the given ROM (tools/hd/build_n64_pack.py). The pack is
# derived from the user's ROM: it is a build artifact, never committed. A missing input — ROM, tex3ds, numpy/Pillow
# — is not an error: the step says so, removes any old pack and exits 0, and the build draws the runtime decode
# (the menu row then reads "n64 textures raw"). A failure of the pack tool itself is an error.
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
ROM=${1:-} OUT=${2:?usage: $0 <rom> <out.pak> [report.tsv]} REPORT=${3:-}
skip() { echo "[n64pack] NOT BUILT: $1 - this build decodes the N64 textures at run time"; rm -f "$OUT"; exit 0; }
[ -f "$ROM" ] || skip "ROM $ROM not found"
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
"$ROOT/tools/hd/build_texset_dump.sh" "$TMP/texset_dump" || { echo "[n64pack] FAILED: texset_dump build" >&2; exit 1; }
"$TMP/texset_dump" "$ROM" "$TMP/n64" >/dev/null || { echo "[n64pack] FAILED: decoding the N64 textures" >&2; exit 1; }
python3 -I "$ROOT/tools/hd/build_n64_pack.py" --n64 "$TMP/n64" --out "$OUT" --tex3ds "$TEX3DS" \
	${REPORT:+--report "$REPORT"} || { echo "[n64pack] FAILED: tools/hd/build_n64_pack.py" >&2; exit 1; }
echo "[n64pack] BUILT: $OUT"
