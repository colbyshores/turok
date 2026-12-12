#!/bin/bash
# test_lightpool_cap.sh <host-binary> -- #24: with the light pool capped to a few entries (TUROK_LIGHTPOOL_CAP) the stager must
# (a) never crash, (b) refuse ONLY stages that need a genuinely new light set (the [lightpool] refused counter), and
# (c) produce the same number of staged frames as an uncapped run. The old reserve-ahead refused repeated-light draws, culled
# records and depth clears for lack of room for an entry they never append.
set -u; B=${1:?binary}; D=$(dirname "$B"); R=$(cd "$(dirname "$0")/.." && pwd)
cd "$D" && ln -sf /mnt/nas/Development/turok/baserom.us.v12.z64 . 2>/dev/null
run(){ env -u DISPLAY TUROK_LIGHTPOOL_CAP=$1 TUROK_STAGEHASH=1 TUROK_CARTDATA=$R/src/PR/cartdata.dat TUROK_ROM=$R/baserom.us.v12.z64 TUROK_FPS=0 TUROK_TICK_FPS=0 TUROK_FAKEINPUT=7 TUROK_WARP=$2 TUROK_PAK=/tmp/lp.pak TUROK_MAX_FRAMES=200 timeout 200 ./turok 2>&1 >/dev/null; }
fail=0
for w in 4002 8491; do
  u=$(run 0 $w | grep -c '^\[stagehash\]'); c=$(run 6 $w); n=$(echo "$c" | grep -c '^\[stagehash\]'); r=$(echo "$c" | grep 'lightpool\] refused' | tail -1)
  [ "$u" = "$n" ] && [ -n "$r" ] && echo "ok   warp $w: $n frames capped == $u uncapped; $r" || { echo "FAIL warp $w: capped $n uncapped $u '$r'"; fail=1; }
done
[ $fail = 0 ] && echo "test_lightpool_cap: PASS" || { echo "test_lightpool_cap: FAIL"; exit 1; }
