#!/usr/bin/env bash
# check.sh -- the repo's gate suite. One PASS/FAIL line per gate; exit 0 only when every gate passes.
#
#   tools/check.sh                          the cheap gates (no game run)
#   tools/check.sh --3ds-build DIR          the finished `make -f Makefile.3ds BUILD=DIR` tree the 3DS gates
#                                           read (default build_3ds)
#   tools/check.sh --full --base-bin BASE   also the host behaviour gates, BASE against this tree's binary
#   tools/check.sh --full --base-bin BASE --bin NEW
#                                           ... against NEW instead of a fresh GFX=egl release build
#   tools/check.sh --help                   this header
#
# The cheap gates, in order:
#   pristine_census          comment, getenv and cfg-key debt within tools/pristine_budget.txt
#   check_unaligned_stores   the ARM11 misaligned-access contract (recompiles from the 3DS build)
#   check_no_fast3d          no rasteriser linked in the 3DS ELF
#   check_fx_arm_ops         the graphics code's per-frame and per-texture functions carry no float->int /
#                            float-compare branch / libm / runtime divide / double in the 3DS objects (CLAUDE.md 9c;
#                            pinned allowances only). Overlaps gates_vfp on the effects; also judges the per-texture
#                            set and libm, which gates_vfp does not (tools/contracts/rule_coverage.md)
#   gates_vfp                CLAUDE.md 9c ARM11/VFP rules from the 3DS objects (R2/R3/R4/R5/R11/T2 ratchet, R10
#                            flags, @vfp-exempt grammar; tools/contracts/vfp_hotpath.md). Recompiles each TU with
#                            -g into DIR/vfpgate (cached by command + include closure: ~5 s warm, ~12 s cold)
#   check_conventions        CLAUDE.md conventions a text scan can hold (tools/check_conventions.py: 3DS forks in the
#                            game tree, raw platform macros, ad-hoc byte swaps, ROM seam, DoApplicationJump, clock,
#                            __stacksize__), ratcheted per file
#   gbi_census               no game TU emits a GBI command (its CLEAN line)
#   check_hwi_sites          the harness markers stay minimal
#   test_*.py, test_*.sh     the fixtures in tools/ (compiled from the real source blocks)
# --full adds, each comparing BASE with NEW (both GFX=egl host builds):
#   golden                   tools/golden_capture.sh, every scene's PNG byte-identical
#   dettick                  tools/dettick_ab.sh (statehash stream and frames, warps 0/2000/6000)
#   selftest                 TUROK_SELFTEST=cullexit,stagecull on both binaries
#   deathtest                tools/deathtest_sweep.sh on NEW: every death ends in the next life or game over,
#                            its cinematics start once, and the fall cinematic is not seen twice
#   farvis                   tools/farvis_monotonic.py on NEW: nothing in view vanishes mid-distance (split policy)
#   heatcap                  tools/heat_capture_check.sh on NEW: every heat tier vs heat off at 8 poses (lava,
#                            pillar torches, two low torches, an energy shot) keeps framebuffer alpha, changes <= 8 %
#                            of pixels, bounded luma change (no smear/seam); the low-torch and shot poses must ALSO
#                            change a minimum share of the frame (never "invisible" again)
#   fcast                    tools/fcast_census.sh on this tree: no float->int conversion overflows (own build)
#
# Every gate runs. A gate that cannot run (no 3DS build, no base binary) is a FAIL, never a skip.
# Logs: $CHECK_OUT (default a fresh /tmp/turok_check.XXXXXX), named after the gate.
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
ROOT=$PWD

B3DS=build_3ds
FULL=0
BASE=""
NEW=""
while [ $# -gt 0 ]; do
	case "$1" in
	--3ds-build) B3DS=${2:?--3ds-build needs a directory}; shift 2 ;;
	--full) FULL=1; shift ;;
	--base-bin) BASE=${2:?--base-bin needs a binary}; shift 2 ;;
	--bin) NEW=${2:?--bin needs a binary}; shift 2 ;;
	-h|--help) sed -n '2,/^set -uo pipefail/p' "$0" | sed -e '/^set -uo pipefail/d' -e 's/^# \{0,1\}//'; exit 0 ;;
	*) echo "check: unknown option $1 (tools/check.sh --help)" >&2; exit 2 ;;
	esac
done
[ "$FULL" = 0 ] && [ -n "$BASE$NEW" ] && { echo "check: --base-bin/--bin need --full" >&2; exit 2; }

export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro} DEVKITARM=${DEVKITARM:-/opt/devkitpro/devkitARM}
export PATH="$DEVKITPRO/tools/bin:$DEVKITARM/bin:$PATH"
OUT=${CHECK_OUT:-$(mktemp -d /tmp/turok_check.XXXXXX)}
mkdir -p "$OUT"
nfail=0
npass=0

result() {   # result <PASS|FAIL> <gate> <detail>
	printf '%-4s  %-26s %s\n' "$1" "$2" "$3"
	if [ "$1" = PASS ]; then npass=$((npass + 1)); else nfail=$((nfail + 1)); fi
}

# run <gate> <pass-regex or ""> <command...>: PASS when the command exits 0 and, if a regex is given,
# its output matches it. The detail is the log's last line.
run() {
	local name=$1 want=$2 log rc
	shift 2
	log="$OUT/$name.log"
	"$@" > "$log" 2>&1
	rc=$?
	if [ $rc -eq 0 ] && { [ -z "$want" ] || grep -qE "$want" "$log"; }; then
		result PASS "$name" "$(grep -v '^[[:space:]]*$' "$log" | tail -n 1 | cut -c1-90)"
	else
		result FAIL "$name" "exit $rc, see $log"
	fi
}

ELF="$B3DS/turok.elf"
run pristine_census 'WITHIN BUDGET' tools/pristine_census.sh
if [ -f "$ELF" ]; then
	run check_unaligned_stores 'PASS' tools/check_unaligned_stores.sh "$B3DS"
	run check_no_fast3d 'PASS' tools/check_no_fast3d.sh "$ELF"
	run check_fx_arm_ops 'PASS' tools/check_fx_arm_ops.sh "$B3DS"
else
	result FAIL check_unaligned_stores "no 3DS build at $B3DS (make -f Makefile.3ds BUILD=$B3DS)"
	result FAIL check_no_fast3d "no ELF at $ELF"
	result FAIL check_fx_arm_ops "no 3DS objects at $B3DS/obj"
fi
run gates_vfp 'gates_vfp: PASS' python3 tools/gates_vfp.py "$B3DS"
run check_conventions 'check_conventions: PASS' python3 tools/check_conventions.py
run gbi_census '^CLEAN:' tools/gbi_census.sh
run check_hwi_sites 'PASS' tools/check_hwi_sites.sh
# the shader gate byte-compares the freshly assembled program against $(BUILD)/<stem>.shbin when
# one is reachable; without this it only ever sees the default build_3ds, not a --3ds-build tree.
export TUROK_SHBIN_DIR="$B3DS"
for t in tools/test_*.py; do
	run "$(basename "$t")" 'PASS' python3 "$t"
done
for t in tools/test_*.sh; do
	run "$(basename "$t")" 'PASS' bash "$t"
done

if [ "$FULL" = 1 ]; then
	if [ -z "$NEW" ]; then
		NEW="$OUT/host/turok"
		GFX=egl TUROK_OUT="$OUT/host" tools/build_port.sh release > "$OUT/host_build.log" 2>&1 \
			|| { result FAIL host_build "see $OUT/host_build.log"; NEW=""; }
	fi
	if [ -z "$BASE" ] || [ ! -x "$BASE" ]; then
		for g in golden dettick selftest; do result FAIL "$g" "no base binary (--base-bin)"; done
	elif [ -z "$NEW" ] || [ ! -x "$NEW" ]; then
		for g in golden dettick selftest; do result FAIL "$g" "no binary for this tree"; done
	else
		golden() {   # both arms into $OUT, then a byte compare of every PNG
			local a="$OUT/golden_base" b="$OUT/golden_new" n=0 same=0 f
			tools/golden_capture.sh --bin "$BASE" --out "$a" || return 1
			tools/golden_capture.sh --bin "$NEW" --out "$b" || return 1
			for f in "$a"/*.png; do
				n=$((n + 1))
				if cmp -s "$f" "$b/$(basename "$f")"; then same=$((same + 1)); else echo "differs: $(basename "$f")"; fi
			done
			echo "golden: $same/$n identical"
			[ "$n" -gt 0 ] && [ "$same" -eq "$n" ]
		}
		run golden 'identical' golden
		OUT_DT="$OUT/dettick"
		run dettick 'IDENTICAL' env OUT="$OUT_DT" tools/dettick_ab.sh "$BASE" "$NEW"
		selftest() {   # both binaries must print both PASS lines
			local b ok=0
			for b in "$BASE" "$NEW"; do
				env -u DISPLAY TUROK_CARTDATA="$ROOT/src/PR/cartdata.dat" TUROK_ROM="$ROOT/baserom.us.v12.z64" \
					TUROK_PAK="$OUT/selftest.pak" TUROK_SELFTEST=cullexit,stagecull TUROK_MAX_FRAMES=5 \
					timeout 300 "$b" 2>&1 | grep -E '^\[(cullexittest|stageculltest)\]' > "$OUT/selftest.lines"
				cat "$OUT/selftest.lines"
				[ "$(grep -c ': PASS$\|-> PASS$' "$OUT/selftest.lines")" -eq 2 ] && ok=$((ok + 1))
			done
			echo "selftest: $ok/2 binaries PASS"
			[ "$ok" -eq 2 ]
		}
		run selftest 'PASS' selftest
	fi
	if [ -n "$NEW" ] && [ -x "$NEW" ]; then
		run deathtest 'deathtest: PASS' env OUT="$OUT/deathtest" tools/deathtest_sweep.sh "$NEW"
		run farvis 'farvis: PASS' python3 tools/farvis_monotonic.py "$NEW"
		run heatcap 'heatcap: PASS' env OUT="$OUT/heatcap" tools/heat_capture_check.sh "$NEW"
	else
		result FAIL deathtest "no binary for this tree"
		result FAIL farvis "no binary for this tree"
		result FAIL heatcap "no binary for this tree"
	fi
	run fcast 'fcast: PASS' env OUT="$OUT/fcast" tools/fcast_census.sh
fi

echo "---"
if [ "$nfail" -gt 0 ]; then
	echo "CHECK FAILED: $nfail gate(s) failed, $npass passed (logs: $OUT)"
	exit 1
fi
echo "CHECK PASSED: $npass gate(s) (logs: $OUT)"
