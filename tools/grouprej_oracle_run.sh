#!/usr/bin/env bash
# grouprej_oracle_run.sh BIN — run the #08 grid-section group-reject oracle across a warp/input matrix.
#
# CScene__DrawEnvironment may skip the whole static-instance loop of a grid section when the union of
# that section's static bounds fails the view rect or the view volume. TUROK_GROUPREJ_ORACLE=1 makes a
# rejected section run the per-instance admission tests anyway; if ANY static would have passed, the
# binary prints 'GROUPREJ MISMATCH' and exit(1). At exit it prints
#   'grouprej oracle: N groups rejected, M statics checked, 0 mismatches'
# Absence of that line is a failure here (never mistaken for zero), and N must be > 0 or the run proved
# nothing (a reject never exercised is a reject never tested).
#
# The last step is the self-test: TUROK_GROUPREJ_SELFTEST=1 forces a reject on a section that
# demonstrably holds an admissible static. The oracle MUST catch that, so the self-test run must exit
# non-zero and print GROUPREJ MISMATCH. A self-test that passes is a broken oracle.
#
#   tools/grouprej_oracle_run.sh /tmp/kilo/out_q08/turok
#   WARPS="0 4002" FAKES=7 FRAMES=300 tools/grouprej_oracle_run.sh BIN
set -u
BIN="${1:-/tmp/kilo/out_q08/turok}"
[ -x "$BIN" ] || { echo "grouprej_oracle_run: binary not executable: $BIN" >&2; exit 2; }
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ROM="${ROM:-$ROOT/baserom.us.v12.z64}"
CARTDATA="${CARTDATA:-$ROOT/src/PR/cartdata.dat}"
WARPS="${WARPS:-8491 4002 0 6000 2000 7999}"
FAKES="${FAKES:-7 12}"
FRAMES="${FRAMES:-600}"
CFG="${CFG:-}"          # optional TUROK_CFG (e.g. a drawdist-2 cfg); empty = the default cfg
FARSPLIT="${FARSPLIT:-}"   # set to 1 to exercise the split (scenery-only visual far clip) policy
status=0
MATRIX_REJ=0

run_one() {   # warp fake extra-env...
  local w="$1" f="$2"; shift 2
  env -u DISPLAY TUROK_CARTDATA="$CARTDATA" TUROK_ROM="$ROM" \
      TUROK_WIN_W=640 TUROK_WIN_H=480 TUROK_FPS=0 TUROK_TICK_FPS=0 TUROK_TICK_DIV=2 \
      TUROK_WARP="$w" TUROK_FAKEINPUT="$f" TUROK_MAX_FRAMES="$FRAMES" \
      ${CFG:+TUROK_CFG="$CFG"} ${FARSPLIT:+TUROK_FAR_SPLIT="$FARSPLIT"} \
      TUROK_GROUPREJ_ORACLE=1 TUROK_GROUPREJ_STATS=1 "$@" \
      timeout 300 "$BIN" 2>&1 >/dev/null | grep -E '^(grouprej oracle|GROUPREJ MISMATCH)'
}

for w in $WARPS; do
  for f in $FAKES; do
    line=$(run_one "$w" "$f")
    oracle=$(printf '%s\n' "$line" | grep '^grouprej oracle:' | tail -1)
    mism=$(printf '%s\n' "$line" | grep '^GROUPREJ MISMATCH' | head -1)
    if [ -n "$mism" ]; then
      echo "warp=$w fake=$f: MISMATCH -> $mism"; status=1
    elif [ -z "$oracle" ]; then
      echo "warp=$w fake=$f: NO ORACLE LINE -- not counted as pass"; status=1
    else
      rej=$(printf '%s' "$oracle" | awk '{print $3}')
      chk=$(printf '%s' "$oracle" | awk '{print $6}')
      mm=$(printf '%s' "$oracle"  | awk '{print $9}')
      MATRIX_REJ=$(( MATRIX_REJ + ${rej:-0} ))
      if [ "${mm:-x}" = "0" ] && [ "${chk:-x}" != "" ] 2>/dev/null; then
        if [ "${rej:-0}" -gt 0 ] 2>/dev/null; then echo "warp=$w fake=$f: PASS  $oracle"
        else echo "warp=$w fake=$f: PASS (no group rejected in this scene)  $oracle"; fi
      else
        echo "warp=$w fake=$f: FAIL  $oracle"; status=1
      fi
    fi
  done
done

if [ "$MATRIX_REJ" -eq 0 ]; then
  echo "matrix: FAIL (no run rejected a single group -- the oracle proved nothing)"; status=1
fi

# self-test: the oracle must be able to fail
line=$(run_one 4002 7 TUROK_GROUPREJ_SELFTEST=1)
if printf '%s\n' "$line" | grep -q '^GROUPREJ MISMATCH'; then
  echo "self-test: PASS (forced reject caught) -> $(printf '%s\n' "$line" | grep '^GROUPREJ MISMATCH' | head -1)"
else
  echo "self-test: FAIL (oracle did not catch a forced bad reject)"; status=1
fi

[ $status -eq 0 ] && echo "grouprej oracle matrix: ALL PASS" || echo "grouprej oracle matrix: FAILURES"
exit $status
