#!/usr/bin/env bash
# deathtest_sweep.sh BIN -- the death-flow oracle: every death must end in the next life or game over.
#
# Runs BIN (a GFX=egl host build) once per warp x kind x timing x seed with TUROK_DEATHTEST
# (src/PR/tengine/deathtest_diag.inc): each run kills the player 3 times at seeded moments with 0, 1 and 2
# lives left and requires him back alive after the resurrect, or, on the last life, GAME OVER and then the
# opening screen (NOTITLE). Kind 0 kills him
# on the ground, kind 1 in the air (a jump or a knock-back). The warps are two levels and the mantis and
# T-rex arenas (their boss-kills-Turok cinematics). Timing 2 and 3 are tick divisors, so every run has
# render-only frames (FPS > TICK, the frames that hid earlier respawn bugs); 2j adds seeded uneven steps
# of 2 to 6 fields, the 3DS frame drops. No wall clock is read (TUROK_TICK_DIV), so a run is a pure
# function of the build and its arguments.
# Kind 3 (FALLWARPS, levels with fall-death pits) drops him into a pit: the fall cinematic must start once
# and he must not rise during it (REPLAY: put back above the camera, he falls past it a second time). Every
# run also fails on a death or resurrect cinematic that starts twice in one death (TWICE) or a death
# cinematic that starts with no kill (REFIRE).
# Exit 0 = every run PASS; 1 = a run printed STUCK, NOTITLE, TWICE, REFIRE, REPLAY or did not finish.
#
#   tools/deathtest_sweep.sh /tmp/new/turok
#   WARPS="2000" TIMINGS="2j" SEEDS="1 2 3 4" JOBS=4 OUT=/tmp/dts tools/deathtest_sweep.sh BIN
#   WARPS="" FALLWARPS="8000" tools/deathtest_sweep.sh BIN       fall deaths only
#
# Control: the build before the mid-air death drop (tmove.c, dead player outside a cinematic) leaves
# every kind 1 run STUCK with the player hanging dead in the air (hp=0 onground=0). The build before the
# stock fall-death descent speed (tmove.c, fall cinematic) fails kind 3 with REPLAY at warps 4000/7000/8000.
set -u
cd "$(dirname "$0")/.."
ROOT="$(pwd)"
[ $# -eq 1 ] || { sed -n 2,25p "$0"; exit 2; }
BIN="$1"
[ -x "$BIN" ] || { echo "deathtest: $BIN is not executable" >&2; exit 2; }
WARPS="${WARPS-1000 2000 4999 8997}"; KINDS="${KINDS:-0 1}"; FALLWARPS="${FALLWARPS-1000 4000 7000 8000}"; TIMINGS="${TIMINGS:-2 3 2j}"; SEEDS="${SEEDS:-1 2}"
JOBS="${JOBS:-$(nproc)}"
OUT="${OUT:-$(mktemp -d /tmp/deathtest.XXXXXX)}"
mkdir -p "$OUT"
export BIN OUT ROOT

one() {   # warp kind timing seed
	local tag="w$1_k$2_t$3_s$4" div="${3%j}" jit=0 res
	[ "$div" != "$3" ] && jit=1
	env -u DISPLAY TUROK_CARTDATA="$ROOT/src/PR/cartdata.dat" TUROK_ROM="$ROOT/baserom.us.v12.z64" \
		TUROK_WIN_W=320 TUROK_WIN_H=240 TUROK_FPS=0 TUROK_TICK_FPS=0 TUROK_TICK_DIV="$div" TUROK_WARP="$1" \
		TUROK_PAK="$OUT/$tag.pak" TUROK_MAX_FRAMES=40000 TUROK_DEATHTEST="$4,$2,3,$jit" \
		timeout 300 "$BIN" 2>&1 >/dev/null | grep '^\[deathtest\]' > "$OUT/$tag.log"
	if grep -q '^\[deathtest\] PASS' "$OUT/$tag.log"; then res=PASS
	elif grep -qE '^\[deathtest\] (STUCK|NOTITLE|TWICE|REFIRE|REPLAY|WRONGCINE|NOFALL) ' "$OUT/$tag.log"; then
		res="$(grep -m1 -E '^\[deathtest\] (STUCK|NOTITLE|TWICE|REFIRE|REPLAY|WRONGCINE|NOFALL) ' "$OUT/$tag.log" | cut -c13-)"
	else res="NO RESULT (see $OUT/$tag.log)"; fi
	echo "deathtest: $tag $res"
}
export -f one

{
for w in $WARPS; do for k in $KINDS; do for t in $TIMINGS; do for s in $SEEDS; do
	echo "$w $k $t $s"
done; done; done; done
for w in $FALLWARPS; do for t in $TIMINGS; do for s in $SEEDS; do
	echo "$w 3 $t $s"
done; done; done
} | xargs -P "$JOBS" -L 1 bash -c 'one "$@"' _ | sort > "$OUT/summary.txt"
cat "$OUT/summary.txt"
n=$(wc -l < "$OUT/summary.txt"); pass=$(grep -c ' PASS$' "$OUT/summary.txt")
if [ "$n" -gt 0 ] && [ "$pass" -eq "$n" ]; then
	echo "deathtest: PASS $pass/$n runs (out=$OUT)"; exit 0
fi
echo "deathtest: FAIL $pass/$n runs passed (out=$OUT)"; exit 1
