#!/usr/bin/env bash
# test_gates_vfp.sh -- self-test of tools/gates_vfp.py: every rule it gates must FAIL on a deliberate violation.
#
# Takes a scratch COPY of a real hot function (turok_n64mtx_to_float, port/src/common/03_matrix_light.inc: 229
# calls/frame), compiles it with the exact Makefile.3ds command of its TU (+ -g), and runs the gate on that
# scratch tree with a one-entry corpus. The clean copy must PASS; each injected violation (float->int, double,
# runtime idiv, a float loop condition, a float loop counter, a hot @hotpath helper, a cold float loop) must
# FAIL with its rule; a libm call must PASS and be reported (R6 is information only); a valid pin must PASS
# and a malformed one FAIL; the ratchet must pass at the baseline count and fail above it; R10 must fail when a
# banned flag (-ffast-math) reaches the compile commands. Needs devkitARM. Prints PASS when all cases behave.
set -u
cd "$(dirname "$0")/.."
export DEVKITARM=${DEVKITARM:-/opt/devkitpro/devkitARM}
T=$(mktemp -d /tmp/test_gates_vfp.XXXXXX); trap 'rm -rf "$T"' EXIT
mkdir -p "$T/src/scratch" "$T/obj/scratch" "$T/b"
CMD=$(make -s -B -f Makefile.3ds BUILD="$T/b" -n "$T/b/turok.elf" | grep -E -- " -c port/src/tgfx_common.c -o " | head -1)
[ -n "$CMD" ] || { echo "test_gates_vfp: no compile command for port/src/tgfx_common.c"; echo "test_gates_vfp: FAIL"; exit 1; }
CMD=${CMD%% -c port/src/tgfx_common.c*}
# the real function, verbatim
FN=$(awk '/^void turok_n64mtx_to_float\(const void \*mtx, float out\[16\]\)$/ {on=1} on {print} on && /^}$/ {exit}' \
	port/src/common/03_matrix_light.inc)
[ -n "$FN" ] || { echo "test_gates_vfp: turok_n64mtx_to_float not found"; echo "test_gates_vfp: FAIL"; exit 1; }
printf '{"captured": "%s", "entries": [{"file": "scratch/hot.c", "symbol": "turok_n64mtx_to_float", "scope": "body", "why": "self-test"}]}\n' \
	"$(date +%F)" > "$T/corpus.json"
PIN_OK='/* @vfp-exempt R2 — self-test: a deliberate float to int conversion. measured n/a. Verified 2026-12-18. */'
PIN_BAD='/* @vfp-exempt R2 — self-test: a pin without its measured part. Verified 2026-12-18. */'
fail=0
# case <name> <expect PASS|FAIL> <must-match regex> <extra-in-loop> [<extra top-level code>] [<baseline row>]
case_() {
	local name=$1 want=$2 re=$3 inj=$4 top=${5:-} base=${6:-} body
	body=$(printf '%s\n' "$FN" | awk -v inj="$inj" '{print} /out\[i \* 4 \+ j \+ 1\] =/ && inj != "" {print "            " inj}')
	{ echo '#include <stdint.h>'; echo '#include <math.h>'
	  echo 'volatile int g_sink, g_div = 3; volatile float g_sinkf;'
	  printf '%s\n' "$top"; printf '%s\n' "$body"; } > "$T/src/scratch/hot.c"
	printf '%s\n' "$base" > "$T/base.tsv"
	if ! (eval "$CMD -g -c $T/src/scratch/hot.c -o $T/obj/scratch/hot.c.o") 2> "$T/cc.err"; then
		echo "FAIL  $name: scratch compile failed: $(tail -1 "$T/cc.err")"; fail=1; return
	fi
	python3 tools/gates_vfp.py "$T/b" --obj-root "$T/obj" --src-root "$T/src" --corpus "$T/corpus.json" \
		--baseline "$T/base.tsv" --no-r10 > "$T/out" 2>&1
	local got; got=$(tail -1 "$T/out" | grep -q 'gates_vfp: PASS' && echo PASS || echo FAIL)
	if [ "$got" = "$want" ] && grep -qE -- "$re" "$T/out"; then
		echo "ok    $name: $got ($(grep -E -m1 -- "$re" "$T/out" | sed 's/^ *//' | cut -c1-110))"
	else
		echo "FAIL  $name: got $got, wanted $want matching /$re/:"; sed 's/^/        /' "$T/out" | tail -8; fail=1
	fi
}
case_ "clean copy (int->float vcvt is not R2)" PASS 'R2 .* hot +0 ' ''
case_ "float->int in the loop (R2)"     FAIL 'R2 NEW .*turok_n64mtx_to_float' 'g_sink = (int)out[i * 4];'
case_ "double math (R4)"                FAIL 'R4 NEW .*turok_n64mtx_to_float' 'out[0] = (float)((double)out[0] * 1.000001);'
case_ "runtime integer divide (R11)"    FAIL 'R11 NEW .*turok_n64mtx_to_float' 'g_sink = g_div / (int)addr[i];'
case_ "float loop condition (R3+T2)"    FAIL 'T2 NEW .*turok_n64mtx_to_float' 'while (out[0] > 1.0f) out[0] -= 0.5f;'
case_ "float loop counter (R5)"         FAIL 'R5 NEW .*turok_n64mtx_to_float' 'for (float t = 0.0f; t < g_sinkf; t += 0.25f) g_sink++;'
case_ "libm sinf (R6 info, not gated)"  PASS 'libm calls: 1 in hot' 'out[1] = sinf(out[1]);'
case_ "valid pin on an R2 violation"    PASS 'gates_vfp: PASS' "$PIN_OK g_sink = (int)out[i * 4];"
case_ "malformed pin (no measured)"     FAIL 'does not parse' "$PIN_BAD g_sink = (int)out[i * 4];"
case_ "pin with an unknown rule"        FAIL 'unknown rule' '/* @vfp-exempt R99 — self-test: no such rule exists here. measured n/a. Verified 2026-12-18. */ g_sink++;'
case_ "ratchet: at the baseline count"  PASS 'gates_vfp: PASS' 'g_sink = (int)out[i * 4];' '' \
	"$(printf 'R2\thot\tscratch/hot.c::turok_n64mtx_to_float\t1')"
case_ "ratchet: above the baseline"     FAIL 'R2 INCREASE' 'g_sink = (int)out[i * 4]; g_sink = (int)out[i * 4 + 1];' '' \
	"$(printf 'R2\thot\tscratch/hot.c::turok_n64mtx_to_float\t1')"
case_ "@hotpath helper with float->int" FAIL 'R2 NEW .*helper' 'g_sink = helper(out[0]);' \
	'/* @hotpath */ static __attribute__((noinline)) int helper(float f) { return (int)f; }'
case_ "same helper, cold (not gated)"   PASS 'gates_vfp: PASS' 'g_sink = helper(out[0]);' \
	'static __attribute__((noinline)) int helper(float f) { return (int)f; }'
case_ "cold float loop condition (T2)"  FAIL 'T2 NEW .*wrap' 'out[2] = wrap(out[2]);' \
	'static __attribute__((noinline)) float wrap(float a) { while (a > 180.0f) a -= 360.0f; return a; }'
case_ "cold T2 with a standing pin"     PASS 'gates_vfp: PASS' 'out[2] = wrap(out[2]);' \
	'static __attribute__((noinline)) float wrap(float a) { /* @vfp-exempt T2 — bounded normalisation, one or two iterations on near-range input. measured n/a. Verified 2026-12-18. */ while (a > 180.0f) a -= 360.0f; return a; }'
# R10: the real Makefile with a banned flag pushed into every compile
python3 tools/gates_vfp.py "$T/b" --obj-root "$T/obj" --src-root "$T/src" --corpus "$T/corpus.json" \
	--baseline "$T/base.tsv" --r10-make-var MATHFLAGS=-ffast-math > "$T/out" 2>&1
if grep -q 'FAIL  R10: .*-ffast-math' "$T/out" && tail -1 "$T/out" | grep -q FAIL; then
	echo "ok    R10 with -ffast-math in MATHFLAGS: FAIL ($(grep -m1 'R10:' "$T/out" | cut -c1-90))"
else
	echo "FAIL  R10 did not catch -ffast-math"; tail -5 "$T/out"; fail=1
fi
[ $fail -eq 0 ] && echo "test_gates_vfp: PASS" || echo "test_gates_vfp: FAIL"
exit $fail
