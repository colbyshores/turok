#!/usr/bin/env bash
# grouprej_split_gate.sh NEW [PARENT] — #08 split-policy (drawdist 2x) gate.
#
# Two checks, both required:
#  1. The split policy must not couple gameplay: with TUROK_FAR_SPLIT=1, the per-tick [statehash] stream at
#     drawdist 2 (TUROK_CFG=dd2.cfg) must be identical to the stock drawdist 1 stream (dd1.cfg) on the SAME
#     binary -- 0 differing tick-hash lines per warp.
#  2. #08 must not change the image: the drawdist-2 frame captured by the NEW binary must be byte-identical
#     to the drawdist-2 frame captured by the PARENT binary (same config, same capture frame).
#
#   tools/grouprej_split_gate.sh /tmp/kilo/out_q08/turok /tmp/kilo/out_final2/turok
#   WARPS="0 4002" PRESENTS=600 CAPTURE=599 DIV=2 tools/grouprej_split_gate.sh NEW PARENT
set -u
NEW="${1:-/tmp/kilo/out_q08/turok}"
PARENT="${2:-/tmp/kilo/out_final2/turok}"
for b in "$NEW" "$PARENT"; do [ -x "$b" ] || { echo "grouprej_split_gate: binary not executable: $b" >&2; exit 2; }; done
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ROM="${ROM:-$ROOT/baserom.us.v12.z64}"
CARTDATA="${CARTDATA:-$ROOT/src/PR/cartdata.dat}"
DD1="${DD1:-/tmp/kilo/out_far/dd1.cfg}"
DD2="${DD2:-/tmp/kilo/out_far/dd2.cfg}"
WARPS="${WARPS:-0 8491 4002 6000}"
PRESENTS="${PRESENTS:-600}"; CAPTURE="${CAPTURE:-599}"; DIV="${DIV:-2}"
OUT="${OUT:-$(mktemp -d /tmp/grsplit.XXXXXX)}"
status=0
mkdir -p "$OUT"

hash_run() {  # warp cfg outfile
  env -u DISPLAY TUROK_CARTDATA="$CARTDATA" TUROK_ROM="$ROM" \
      TUROK_WIN_W=640 TUROK_WIN_H=480 TUROK_FPS=0 TUROK_TICK_FPS=0 TUROK_TICK_DIV="$DIV" \
      TUROK_STATEHASH=1 TUROK_FAR_SPLIT=1 TUROK_CFG="$2" TUROK_WARP="$1" \
      TUROK_MAX_FRAMES="$((PRESENTS+20))" \
      timeout 300 "$NEW" 2>&1 >/dev/null | grep '^\[statehash\]' > "$3"
}

echo "== 1. split-2x tick state hash == stock 1x (same binary, $NEW) =="
for w in $WARPS; do
  hash_run "$w" "$DD1" "$OUT/w$w.dd1"
  hash_run "$w" "$DD2" "$OUT/w$w.dd2"
  na=$(wc -l < "$OUT/w$w.dd1"); nb=$(wc -l < "$OUT/w$w.dd2")
  d=$(cmp -s "$OUT/w$w.dd1" "$OUT/w$w.dd2" && echo 0 || diff "$OUT/w$w.dd1" "$OUT/w$w.dd2" | grep -c '^[<>]')
  if [ "$na" -eq 0 ] || [ "$nb" -eq 0 ]; then echo "warp $w: NO HASH LINES (dd1=$na dd2=$nb)"; status=1
  elif [ "$d" != 0 ]; then echo "warp $w: $d differing tick-hash lines (dd1=$na dd2=$nb)"; status=1
  else echo "warp $w: 0 differing tick-hash lines ($na lines each)"; fi
done

echo "== 2. drawdist-2 frame: NEW vs PARENT (must be byte-identical) =="
for w in $WARPS; do
  for tag in NEW PARENT; do
    bin="$NEW"; [ "$tag" = PARENT ] && bin="$PARENT"
    env -u DISPLAY TUROK_CARTDATA="$CARTDATA" TUROK_ROM="$ROM" \
        TUROK_WIN_W=640 TUROK_WIN_H=480 TUROK_FPS=0 TUROK_TICK_FPS=0 TUROK_TICK_DIV="$DIV" \
        TUROK_FAR_SPLIT=1 TUROK_CFG="$DD2" TUROK_WARP="$w" \
        TUROK_MAX_FRAMES="$((PRESENTS+20))" TUROK_CAPTURE_FRAME="$CAPTURE" \
        TUROK_CAPTURE_PATH="$OUT/d2-$w-$tag.png" \
        timeout 300 "$bin" >/dev/null 2>&1
  done
  if [ ! -s "$OUT/d2-$w-NEW.png" ] || [ ! -s "$OUT/d2-$w-PARENT.png" ]; then
    echo "warp $w: frame MISSING"; status=1
  elif cmp -s "$OUT/d2-$w-NEW.png" "$OUT/d2-$w-PARENT.png"; then echo "warp $w: drawdist-2 frame SAME ($w, present $CAPTURE)"
  else echo "warp $w: drawdist-2 frame DIFF"; status=1; fi
done

[ $status -eq 0 ] && echo "grouprej split gate: PASS (out=$OUT)" || echo "grouprej split gate: FAIL (out=$OUT)"
exit $status
