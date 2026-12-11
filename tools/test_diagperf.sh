#!/bin/bash
# test_diagperf.sh -- B2 regression: the [diagperf] window max must cover exactly the same 240 intervals as
# the counts. The REAL block is cut out of port/src/os_shim.c (not re-typed) and driven with a synthetic
# clock: a 90 ms interval must stay in max for as long as it stays in >50ms, and a >511 ms spike must be
# reported exactly (the 1 ms histogram saturates at 511).
set -u
cd "$(dirname "$0")/.."
W=$(mktemp -d /tmp/diagperf.XXXXXX); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/sdmc:/3ds/turok"
python3 - "$W" <<'PY'
import sys,re
w=sys.argv[1]; s=open('port/src/os_shim.c').read()
a=s.index('    /* Present-interval diagnostic'); b=s.index('#endif',a)
blk=s[a:b]
open(w+'/blk.inc','w').write(blk)
PY
cat > "$W/t.c" <<'C'
#include <stdio.h>
#include <stdlib.h>
static unsigned long long ms = 1000;
unsigned long long osGetTime(void){ return ms; }
int g_cfg_diagperf = 1;
static void present(void){
#include "blk.inc"
}
int main(int argc, char **argv){
  int spike_at = atoi(argv[1]); unsigned spike = (unsigned)atoi(argv[2]); int n = atoi(argv[3]);
  present();
  for (int i = 1; i <= n; i++){ ms += (i == spike_at) ? spike : 16; present(); }
  return 0; }
C
cc -std=gnu11 -O1 -I"$W" "$W/t.c" -o "$W/t" || { echo "build FAILED"; exit 1; }
fail=0
run() { # spike_at spike_ms n  -> last report line
  rm -f "$W/sdmc:/3ds/turok/boot.log"; (cd "$W" && ./t $1 $2 $3); tail -1 "$W/sdmc:/3ds/turok/boot.log"; }
want() { local got; got=$(run $1 $2 $3); [[ "$got" == *"$4"* ]] && echo "ok   $1/$2/$3 -> $4" || { echo "FAIL $1/$2/$3: want '$4' got '$got'"; fail=1; }; }
want 110 90  240 'last240 p50=16ms p95=16ms max=90ms >33ms=1 >50ms=1'   # the case the old code lost
want 110 90  120 'max=90ms >33ms=1 >50ms=1'                              # window shorter than 240
want 110 700 240 'max=700ms'                                              # beyond the 511 bucket: exact
want 110 90  480 'max=16ms >33ms=0 >50ms=0'                               # rolled out of the window: all three agree
[ $fail = 0 ] && echo "test_diagperf: PASS" || { echo "test_diagperf: FAIL"; exit 1; }
