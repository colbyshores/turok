#!/usr/bin/env bash
# instscan_census_run.sh BIN — host-only #12 animated-instance stride census (TUROK_INSTSCAN_CENSUS=1).
#
# For each warp and each TUROK_FAKEINPUT mode, runs BIN for FRAMES presents with the census active and
# prints the census table the binary emits at exit. The census is observational: it counts, per present,
# the total animated-instance slots, how many pass each early-out of CScene__DrawInstances, how many are
# Drawn / queued / killed, and the fraction the FIRST cheap test (m_pceObjectInfo == NULL) skips. It never
# changes what is drawn.
#
#   tools/instscan_census_run.sh /tmp/kilo/out_q12/turok
#   WARPS="0 2000" FAKES=7 FRAMES=600 tools/instscan_census_run.sh BIN
set -u
BIN="${1:-/tmp/kilo/out_q12/turok}"
[ -x "$BIN" ] || { echo "instscan_census_run: binary not executable: $BIN" >&2; exit 2; }
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ROM="${ROM:-$ROOT/baserom.us.v12.z64}"
CARTDATA="${CARTDATA:-$ROOT/src/PR/cartdata.dat}"
WARPS="${WARPS:-8491 4002 0 6000 2000 7999}"
FAKES="${FAKES:-7 12}"
FRAMES="${FRAMES:-600}"
for w in $WARPS; do
  for f in $FAKES; do
    echo "===== warp=$w fake=$f frames=$FRAMES ====="
    env -u DISPLAY TUROK_CARTDATA="$CARTDATA" TUROK_ROM="$ROM" \
        TUROK_WIN_W=640 TUROK_WIN_H=480 TUROK_FPS=0 TUROK_TICK_FPS=0 TUROK_TICK_DIV=2 \
        TUROK_WARP="$w" TUROK_FAKEINPUT="$f" TUROK_MAX_FRAMES="$FRAMES" \
        TUROK_INSTSCAN_CENSUS=1 \
        timeout 300 "$BIN" 2>&1 >/dev/null | grep '^instscan census'
  done
done
