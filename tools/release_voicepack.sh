#!/usr/bin/env bash
# tools/release_voicepack.sh - make sure voicepack/voices.pak exists for a release; build it if not.
#
# `make -f Makefile.3ds release` calls this first. The 3DS build defaults to the DSP voice backend
# (-DTUROK_VOICE_DEFAULT=1), which plays the sound from this pack. Without it the game falls back to the
# CPU software mixer, which costs the Old 3DS audio time, so a release must never ship without the pack.
# The pack is derived from the owner's ROM: git-ignored, never committed.
#
#   tools/release_voicepack.sh            # no-op when voicepack/voices.pak exists
#   FORCE=1 tools/release_voicepack.sh    # rebuild it from the ROM
set -eu
cd "$(dirname "$0")/.."
PACK=voicepack/voices.pak
if [ -f "$PACK" ] && [ "${FORCE:-0}" != 1 ]; then
  echo "[voicepack] using $PACK ($(stat -c %s "$PACK") bytes)"
  exit 0
fi
[ -f baserom.us.v12.z64 ] || { echo "[voicepack] FAIL: baserom.us.v12.z64 is missing, cannot build the pack" >&2; exit 1; }
OUT=$(mktemp -d "${TMPDIR:-/tmp}/turok_vp_host.XXXXXX")
trap 'rm -rf "$OUT"' EXIT
echo "[voicepack] building the host binary the pack tool runs (GFX=egl, $OUT)..."
# no texture packs for this throwaway binary, even when the caller exported TUROK_HD_SRC / TUROK_N64PACK
env -u TUROK_HD_SRC TUROK_N64PACK=0 GFX=egl TUROK_OUT="$OUT" tools/build_port.sh >"$OUT/build.log" 2>&1 \
  || { tail -20 "$OUT/build.log" >&2; echo "[voicepack] FAIL: host build" >&2; exit 1; }
tools/build_voicepack.sh --bin "$OUT/turok"
[ -s "$PACK" ] || { echo "[voicepack] FAIL: $PACK was not produced" >&2; exit 1; }
echo "[voicepack] built $PACK ($(stat -c %s "$PACK") bytes)"
