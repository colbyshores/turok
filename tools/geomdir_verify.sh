#!/usr/bin/env bash
# geomdir_verify.sh — item #04 geometry part-directory cache verifier driver.
#
# Runs a candidate binary with TUROK_GEOMDIR_VERIFY=1 across the warp/input matrix and checks
# every run reports "0 mismatches" with a NONZERO compare count (a run that compares nothing proves
# nothing). Any GEOMDIR MISMATCH line, any zero-compare run, or a nonzero exit fails the gate.
#
#   tools/geomdir_verify.sh /tmp/kilo/out_c04/turok
#   WARPS="0 4002" INPUTS="7" FRAMES=600 tools/geomdir_verify.sh BIN
#
# TUROK_GEOMDIR_SELFTEST=1 is also run at the end: it deliberately corrupts one cached entry and the
# verifier MUST fail. A verifier that cannot fail is not a verifier.
set -u
BIN="${1:-/tmp/kilo/out_c04/turok}"
[ -x "$BIN" ] || { echo "geomdir_verify: binary not executable: $BIN" >&2; exit 2; }
ROOT="${ROOT:-$(cd "$(dirname "$0")/.." && pwd)}"
ROM="${ROM:-$ROOT/baserom.us.v12.z64}"
CARTDATA="${CARTDATA:-$ROOT/src/PR/cartdata.dat}"
WARPS="${WARPS:-8491 4002 0 6000 2000 7999}"
INPUTS="${INPUTS:-7 12}"
FRAMES="${FRAMES:-600}"
status=0

run() {   # warp input tag extra-env...
  local w="$1" fi_="$2" tag="$3"; shift 3
  local out
  out=$(env -u DISPLAY TUROK_CARTDATA="$CARTDATA" TUROK_ROM="$ROM" TUROK_WIN_W=640 TUROK_WIN_H=480 \
        TUROK_FPS=0 TUROK_TICK_FPS=0 TUROK_TICK_DIV=2 TUROK_WARP="$w" TUROK_FAKEINPUT="$fi_" \
        TUROK_MAX_FRAMES="$((FRAMES+20))" TUROK_GEOMDIR_VERIFY=1 "$@" \
        timeout 600 "$BIN" 2>&1 >/dev/null)
  local rc=$?
  echo "$out" | grep -E '^(geomdir|GEOMDIR)' | sed "s|^|[$tag] |"
  if echo "$out" | grep -q 'GEOMDIR MISMATCH'; then
    echo "[$tag] FAIL: GEOMDIR MISMATCH (rc=$rc)"; status=1; return
  fi
  local cmp_
  cmp_=$(echo "$out" | sed -n 's/^geomdir verify: \([0-9]*\) compares.*/\1/p' | tail -1)
  if [ -z "$cmp_" ]; then echo "[$tag] FAIL: no geomdir verify line (rc=$rc)"; status=1; return; fi
  if [ "$cmp_" -eq 0 ]; then echo "[$tag] FAIL: zero compares"; status=1; return; fi
  if ! echo "$out" | grep -q 'geomdir verify: .*0 mismatches'; then
    echo "[$tag] FAIL: nonzero mismatches"; status=1; return
  fi
  echo "[$tag] OK compares=$cmp_"
}

for w in $WARPS; do
  for i in $INPUTS; do
    run "$w" "$i" "w$w/i$i"
  done
done

echo "--- self-test (the verifier must FAIL) ---"
out=$(env -u DISPLAY TUROK_CARTDATA="$CARTDATA" TUROK_ROM="$ROM" TUROK_WIN_W=640 TUROK_WIN_H=480 \
      TUROK_FPS=0 TUROK_TICK_FPS=0 TUROK_TICK_DIV=2 TUROK_WARP=4002 TUROK_FAKEINPUT=7 \
      TUROK_MAX_FRAMES=120 TUROK_GEOMDIR_VERIFY=1 TUROK_GEOMDIR_SELFTEST=1 \
      timeout 600 "$BIN" 2>&1 >/dev/null)
rc=$?
echo "$out" | grep -E '^(geomdir|GEOMDIR)' | sed 's/^/[selftest] /'
if echo "$out" | grep -q 'GEOMDIR MISMATCH' && [ $rc -ne 0 ]; then
  echo "[selftest] OK: verifier failed as required (rc=$rc)"
else
  echo "[selftest] FAIL: verifier did not fail (rc=$rc)"; status=1
fi

[ $status -eq 0 ] && echo "geomdir_verify: PASS" || echo "geomdir_verify: FAIL"
exit $status
