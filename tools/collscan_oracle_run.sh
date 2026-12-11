#!/usr/bin/env bash
# collscan_oracle_run.sh BIN — run the #13 collision-scan oracle across a warp/input matrix.
#
# For each warp and each TUROK_FAKEINPUT mode, runs BIN for 600 frames with the collision-list
# build active (TUROK_TICK_DIV=2) and TUROK_COLLSCAN_ORACLE=1. The oracle runs BOTH the candidate
# scan and the original full scan every build and compares the ordered output lists element by
# element; any difference prints 'COLLSCAN MISMATCH' and exit(1). At exit it prints
# 'collscan oracle: N compares, M mismatches, candidates/total statics=X/Y'. Absence of that line
# is treated as a failure here (never mistaken for zero).
#
#   tools/collscan_oracle_run.sh /tmp/kilo/out_c13/turok
set -u
BIN="${1:-/tmp/kilo/out_c13/turok}"
[ -x "$BIN" ] || { echo "collscan_oracle_run: binary not executable: $BIN" >&2; exit 2; }
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ROM="${ROM:-$ROOT/baserom.us.v12.z64}"
CARTDATA="${CARTDATA:-$ROOT/src/PR/cartdata.dat}"
WARPS="${WARPS:-8491 4002 0 6000 2000 7999}"
FAKES="${FAKES:-7 12}"
FRAMES="${FRAMES:-600}"
status=0
for w in $WARPS; do
  for f in $FAKES; do
    line=$(env -u DISPLAY TUROK_CARTDATA="$CARTDATA" TUROK_ROM="$ROM" \
        TUROK_WIN_W=640 TUROK_WIN_H=480 TUROK_FPS=0 TUROK_TICK_FPS=0 TUROK_TICK_DIV=2 \
        TUROK_WARP="$w" TUROK_FAKEINPUT="$f" TUROK_MAX_FRAMES="$FRAMES" \
        TUROK_COLLSCAN_ORACLE=1 TUROK_COLLSCAN_STATS=1 \
        timeout 300 "$BIN" 2>&1 >/dev/null | grep -E '^(collscan oracle|COLLSCAN MISMATCH)')
    rc=$?
    oracle=$(printf '%s\n' "$line" | grep '^collscan oracle:' | tail -1)
    mism=$(printf '%s\n' "$line" | grep '^COLLSCAN MISMATCH' | head -1)
    if [ -n "$mism" ]; then
      echo "warp=$w fake=$f: MISMATCH -> $mism"; status=1
    elif [ -z "$oracle" ]; then
      echo "warp=$w fake=$f: NO ORACLE LINE (rc=$rc) -- not counted as pass"; status=1
    else
      cmp=$(printf '%s' "$oracle" | sed -n 's/.*oracle: \([0-9]*\) compares.*/\1/p')
      mm=$(printf '%s' "$oracle"  | sed -n 's/.*compares, \([0-9]*\) mismatches.*/\1/p')
      if [ "${mm:-x}" = "0" ] && [ "${cmp:-0}" -gt 0 ] 2>/dev/null; then
        echo "warp=$w fake=$f: PASS  $oracle"
      else
        echo "warp=$w fake=$f: FAIL  $oracle"; status=1
      fi
    fi
  done
done
[ $status -eq 0 ] && echo "collscan oracle matrix: ALL PASS" || echo "collscan oracle matrix: FAILURES"
exit $status
