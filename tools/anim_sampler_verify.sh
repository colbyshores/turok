#!/usr/bin/env bash
# anim_sampler_verify.sh — bit-for-bit oracle check for the item #03 per-draw animation sampler.
#
# Runs a binary built with -DTUROK_ANIM_SAMPLER_VERIFY (every sampled node is also sampled by the
# original CGameObjectInstance__GetNodeRot/GetNodePos and compared byte for byte) over a warp x
# fake-input matrix and reports any [animverify] mismatch line plus the [animcensus] line each run
# prints at exit. Exit 0 = no mismatch anywhere, 1 = at least one mismatch, 2 = setup error.
#
#   tools/anim_sampler_verify.sh /tmp/kilo/out_q_anim_verify/turok
#   WARPS="8491 4002" FAKEINPUTS="7 12" FRAMES=600 tools/anim_sampler_verify.sh BIN
#
# Environment: WARPS ["8491 4002 7999 2252 4008 2000 0"], FAKEINPUTS ["7 12"], FRAMES [600],
#              OUT [/tmp/anim_sampler_verify], ROM / CARTDATA [repo-relative].
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN=${1:-}
[ -x "$BIN" ] || { echo "usage: $0 VERIFY_BIN" >&2; exit 2; }
WARPS=${WARPS:-"8491 4002 7999 2252 4008 2000 0"}
FAKEINPUTS=${FAKEINPUTS:-"7 12"}
FRAMES=${FRAMES:-600}
OUT=${OUT:-/tmp/anim_sampler_verify}
ROM=${ROM:-$ROOT/baserom.us.v12.z64}
CARTDATA=${CARTDATA:-$ROOT/src/PR/cartdata.dat}
mkdir -p "$OUT"
rc=0
for w in $WARPS; do
  for f in $FAKEINPUTS; do
    tag="w${w}_f${f}"
    env -u DISPLAY TUROK_CARTDATA="$CARTDATA" TUROK_ROM="$ROM" \
        TUROK_WIN_W=640 TUROK_WIN_H=480 TUROK_FPS=0 TUROK_TICK_FPS=0 \
        TUROK_WARP="$w" TUROK_FAKEINPUT="$f" TUROK_MAX_FRAMES="$FRAMES" \
        TUROK_ANIM_CENSUS=1 timeout 900 "$BIN" > "$OUT/$tag.out" 2> "$OUT/$tag.err"
    ec=$?
    nm=$(grep -ac '^\[animverify\]' "$OUT/$tag.err")
    cen=$(grep -a '^\[animcensus\]' "$OUT/$tag.err" | tail -1)
    frames=$(grep -ac '^\[turok\] frame' "$OUT/$tag.out")
    if [ "$nm" -gt 0 ]; then
      rc=1
      echo "$tag: MISMATCH ($nm lines, exit $ec, $frames frame lines)"
      grep -a '^\[animverify\]' "$OUT/$tag.err" | head -5
    elif [ "$ec" -ne 0 ]; then
      rc=1
      echo "$tag: EXIT $ec with no mismatch line (last stderr): $(tail -1 "$OUT/$tag.err")"
    elif ! printf '%s' "$cen" | grep -Eq 'oracleGetterCalls=[1-9][0-9]*' || ! printf '%s' "$cen" | grep -Eq 'hoistChecks=[1-9][0-9]*'; then
      # a binary built WITHOUT -DTUROK_ANIM_SAMPLER_VERIFY, or a scene that never posed an actor, emits no
      # [animverify] line either: that is not a pass.
      rc=1
      echo "$tag: VACUOUS (no oracle comparisons observed; need a VERIFY build and a scene that poses actors): $cen"
    else
      echo "$tag: OK (exit $ec, $frames frame lines) $cen"
    fi
  done
done
exit $rc
