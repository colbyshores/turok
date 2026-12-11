#!/usr/bin/env bash
# bounds_verify.sh BIN — #16 decode-cache verifier census (host only).
#
# Runs BIN under TUROK_BOUNDS_VERIFY=1 over several warps with synthetic input, in both the
# deterministic render/tick mode (TUROK_FPS=0 TUROK_TICK_FPS=0, the dettick/golden mode) and the
# real-time alpha path (TUROK_FPS=60 TUROK_TICK_FPS=30, the path that drives the second
# CalculateOrientationMatrix call per tick under B7). The verifier re-runs the ORIGINAL bounds
# decode + transform + enclose on every call and bit-compares the eight world corners and
# m_BoundsRect, so every line printed must read "0 mismatches" with a NONZERO compare count.
#
#   tools/bounds_verify.sh /tmp/kilo/out_c16/turok
#   WARPS="0 8491" FRAMES=600 tools/bounds_verify.sh /tmp/kilo/out_c16/turok
#
# Exit 0 = every run reported 0 mismatches and nonzero compares; 1 otherwise.
set -u
[ $# -ge 1 ] || { sed -n 2,12p "$0"; exit 2; }
BIN="$1"
[ -x "$BIN" ] || { echo "bounds_verify: binary not executable: $BIN" >&2; exit 2; }
ROOT="${ROOT:-$(cd "$(dirname "$0")/.." && pwd)}"
ROM="${ROM:-$ROOT/baserom.us.v12.z64}"
CARTDATA="${CARTDATA:-$ROOT/src/PR/cartdata.dat}"
WARPS="${WARPS:-8491 4002 0 6000 2000 7999}"
FAKES="${FAKES:-7 12}"
FRAMES="${FRAMES:-600}"
status=0

run() {   # tag extra-env...
  local tag="$1"; shift
  local out
  out=$(env -u DISPLAY TUROK_CARTDATA="$CARTDATA" TUROK_ROM="$ROM" TUROK_WIN_W=640 TUROK_WIN_H=480 \
        TUROK_BOUNDS_VERIFY=1 TUROK_MAX_FRAMES="$FRAMES" "$@" timeout 600 "$BIN" 2>&1 | grep -E '^(bounds verify:|BOUNDS MISMATCH)' | tail -1)
  if [ -z "$out" ]; then echo "bounds_verify: $tag: NO VERIFIER LINE"; status=1; return; fi
  echo "bounds_verify: $tag: $out"
  case "$out" in
    *"0 mismatches"*) : ;;
    *) status=1 ;;
  esac
  case "$out" in
    "bounds verify: 0 compares"*) status=1 ;;
  esac
}

for w in $WARPS; do
  for f in $FAKES; do
    run "w$w.fake$f.dettick"   TUROK_WARP="$w" TUROK_FAKEINPUT="$f" TUROK_FPS=0 TUROK_TICK_FPS=0 TUROK_TICK_DIV=2
    run "w$w.fake$f.realtime"  TUROK_WARP="$w" TUROK_FAKEINPUT="$f" TUROK_FPS=60 TUROK_TICK_FPS=30
  done
done

[ $status -eq 0 ] && echo "bounds_verify: PASS (0 mismatches, nonzero compares on every run)" \
                  || echo "bounds_verify: FAIL"
exit $status
