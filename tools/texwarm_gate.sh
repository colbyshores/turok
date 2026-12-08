#!/bin/bash
# texwarm_gate.sh — roadmap M2b: the runtime level walk (src/PR/tengine/texwarm.c) must produce
# EXACTLY the warm order the offline model (tools/texwarm_census.py) predicts, per level.
#
# For each warp: run the headless binary with `texwarm 1` until the walk logs
#   [texwarm] enum level=L spawn=X,Z ... n=N fnv=F
# then ask the census for `--order L X Z` (same spawn floats, same double arithmetic, same
# tie-break) and compare n/fnv. Exit 1 on any mismatch, or if a warp never logged an enum line
# (the instrument did not fire is a failure, not a pass).
#
#   tools/texwarm_gate.sh                       # default warps
#   TUROK_BIN=/tmp/x/turok tools/texwarm_gate.sh
#
# Environment: TUROK_BIN [/tmp/tbx_tex/turok], TUROK_ROM [baserom.us.v12.z64],
#              TEXWARM_GATE_WARPS ["0 2000 3000 6000 8000"], TEXWARM_GATE_FRAMES [120]
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN=${TUROK_BIN:-/tmp/tbx_tex/turok}
ROM=${TUROK_ROM:-$ROOT/baserom.us.v12.z64}
WARPS=${TEXWARM_GATE_WARPS:-0 2000 3000 6000 8000}
FRAMES=${TEXWARM_GATE_FRAMES:-120}
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

[ -x "$BIN" ] || { echo "texwarm_gate: no executable at $BIN" >&2; exit 2; }
[ -f "$ROM" ] || { echo "texwarm_gate: no cartridge at $ROM" >&2; exit 2; }
printf 'texwarm 1\n' > "$WORK/turok.cfg"

fail=0
for w in $WARPS; do
	env TUROK_CFG="$WORK/turok.cfg" TUROK_TEXSTATS=1 TUROK_ROM="$ROM" TUROK_WARP="$w" \
		TUROK_MAX_FRAMES="$FRAMES" TUROK_FPS=0 TUROK_NOAUDIO=1 \
		timeout 300 "$BIN" > "$WORK/run_$w.log" 2>&1
	line=$(grep -m1 '^\[texwarm\] enum ' "$WORK/run_$w.log")
	if [ -z "$line" ]; then
		echo "[texwarm_gate] warp $w  FAIL: no enum line (instrument did not fire)"
		fail=1; continue
	fi
	lvl=$(sed -E 's/.* level=([0-9]+) .*/\1/' <<<"$line")
	xz=$(sed -E 's/.* spawn=([^ ]+) .*/\1/' <<<"$line")
	n=$(sed -E 's/.* n=([0-9]+) .*/\1/' <<<"$line")
	fnv=$(sed -E 's/.* fnv=([0-9a-f]+) .*/\1/' <<<"$line")
	ref=$(python3 "$ROOT/tools/texwarm_census.py" --rom "$ROM" --order "$lvl" "${xz%,*}" "${xz#*,}" | head -1)
	rn=$(sed -E 's/.* n=([0-9]+) .*/\1/' <<<"$ref")
	rf=$(sed -E 's/.* fnv=([0-9a-f]+).*/\1/' <<<"$ref")
	if [ "$n" = "$rn" ] && [ "$fnv" = "$rf" ]; then
		echo "[texwarm_gate] warp $w  level $lvl  n=$n fnv=$fnv  PASS"
	else
		echo "[texwarm_gate] warp $w  level $lvl  runtime n=$n fnv=$fnv  census n=$rn fnv=$rf  FAIL"
		fail=1
	fi
done
[ $fail = 0 ] && echo "[texwarm_gate] PASS" || echo "[texwarm_gate] FAIL"
exit $fail
