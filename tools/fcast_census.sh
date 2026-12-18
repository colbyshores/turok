#!/usr/bin/env bash
# fcast_census.sh -- no float to integer conversion may overflow its type in a host run.
#
#   tools/fcast_census.sh                builds a `tools/build_port.sh fcast` binary, then runs the scenes
#   tools/fcast_census.sh --bin PATH     uses an existing fcast build
#
# Why: the N64 (trunc.w.s), the 3DS (vcvt.s32.f32) and the 32-bit x86 PC (x87 FISTP) disagree about
# a float that does not fit its integer type. Converting to a 16-bit type, the N64 and the 3DS wrap modulo
# 65536 while the PC stores -32768. The sky's texture coordinates rely on the wrap, so the PC sky
# was smeared into stripes on about half its triangles. port/include/turok_cvt.h (TUROK_F2S16) is the
# conversion that wraps on all three; this census finds any conversion that still overflows.
#
# The fcast build compiles every host TU with -fsanitize=float-cast-overflow (recover mode), so
# each overflowing conversion prints one "runtime error: ... is outside the range of representable
# values" line with its file and line. PASS = no such line in any scene. Each scene is a
# deterministic headless run (TUROK_TICK_DIV, so render-only frames are exercised too).
# Not covered: code no scene reaches, and conversions whose operand only overflows in other states.
set -u
cd "$(dirname "$0")/.."
ROOT=$PWD
BIN=""
case "${1:-}" in
	--bin) BIN=${2:?--bin needs a path} ;;
	"") ;;
	*) echo "usage: $0 [--bin fcast-binary]" >&2; exit 2 ;;
esac
OUT=${OUT:-$(mktemp -d /tmp/fcast.XXXXXX)}
mkdir -p "$OUT"
if [ -z "$BIN" ]; then
	GFX=egl TUROK_OUT="$OUT/build" tools/build_port.sh fcast > "$OUT/build.log" 2>&1 \
		|| { echo "fcast: BUILD FAILED (see $OUT/build.log)"; exit 1; }
	BIN="$OUT/build/turok"
fi
[ -x "$BIN" ] || { echo "fcast: no binary $BIN" >&2; exit 1; }

# name | frames | env. Patrol (walk + sweep turn) through the hub and the levels with a sky, a walk looking
# up at it, the boss arena, the title/attract front end, the pause menu and the map.
SCENES="
w0|900|TUROK_WARP=0 TUROK_FAKEINPUT=7
w1000|900|TUROK_WARP=1000 TUROK_FAKEINPUT=7
w1000up|600|TUROK_WARP=1000 TUROK_FAKEINPUT=3 TUROK_QA_PITCH=0.7
w2000|900|TUROK_WARP=2000 TUROK_FAKEINPUT=7
w5000|900|TUROK_WARP=5000 TUROK_FAKEINPUT=7
w6000|600|TUROK_WARP=6000 TUROK_FAKEINPUT=5
w8000|900|TUROK_WARP=8000 TUROK_FAKEINPUT=7
title|1600|
pause|300|TUROK_WARP=0 TUROK_FAKEINPUT=9
map|400|TUROK_WARP=0 TUROK_FAKEINPUT=8
"
printf '%s' "$SCENES" | while IFS='|' read -r name frames envs; do
	[ -n "$name" ] || continue
	# shellcheck disable=SC2086
	env -u DISPLAY UBSAN_OPTIONS=print_stacktrace=0 TUROK_CFG="$ROOT/docs/gbi-free/golden/capture.cfg" \
		TUROK_CARTDATA="$ROOT/src/PR/cartdata.dat" TUROK_ROM="$ROOT/baserom.us.v12.z64" \
		TUROK_PAK="$OUT/$name.pak" TUROK_WIN_W=640 TUROK_WIN_H=480 TUROK_FPS=0 TUROK_TICK_FPS=0 \
		TUROK_TICK_DIV=4,0.125 TUROK_MAX_FRAMES="$frames" $envs timeout 300 "$BIN" > "$OUT/$name.log" 2>&1
	rc=$?
	n=$(grep -c 'is outside the range of representable values' "$OUT/$name.log")
	echo "fcast: $name rc=$rc overflowing conversions=$n"
	[ "$rc" -eq 0 ] || echo "fcast: $name did not exit cleanly"
done
sites=$(cat "$OUT"/*.log | grep 'is outside the range of representable values' \
	| sed -e "s#^$ROOT/##" -e 's/: runtime error: .* is outside/: outside/' | sort | uniq -c)
bad=$(grep -L 'exited cleanly' "$OUT"/w*.log "$OUT"/title.log "$OUT"/pause.log "$OUT"/map.log 2>/dev/null)
if [ -n "$sites" ]; then
	echo "$sites"
	echo "fcast: FAIL (overflowing float->int conversions above; logs: $OUT)"
	exit 1
fi
if [ -n "$bad" ]; then
	echo "fcast: FAIL (a scene did not finish: $bad)"
	exit 1
fi
echo "fcast: PASS (no float->int conversion overflowed in 10 scenes; logs: $OUT)"
