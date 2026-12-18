#!/usr/bin/env bash
# test_f2s16.sh -- TUROK_F2S16 (port/include/turok_cvt.h) wraps like the N64 and the 3DS on the PC build.
#
# Compiles the real header with the host build's compiler mode (gcc -m32, x87 float math, -O0 and -O1)
# and checks values inside and outside the 16-bit range against the N64 result: truncate toward zero,
# keep the low 16 bits. It also reports what a direct (short) cast gives here, which is the hazard the
# macro exists for (-32768 for every out-of-range value under x87). See tools/fcast_census.sh.
set -u
cd "$(dirname "$0")/.."
T=$(mktemp -d /tmp/test_f2s16.XXXXXX)
cat > "$T/t.c" <<'EOF'
#include <stdio.h>
#include "turok_cvt.h"
/* volatile so the compiler converts at run time, as the game does */
static volatile float in[] = { 0.0f, 1.9f, -1.9f, 32767.0f, -32768.0f, 32768.0f, -32769.0f, 65533.3f,
                               -79690.9f, 51382.0f, 98303.5f, -131071.0f };
static short ref(float f) { long long i = (long long) f; i &= 0xffff; return (short) (i >= 0x8000 ? i - 0x10000 : i); }
int main(void)
{
    int k, bad = 0, sat = 0, n = (int) (sizeof in / sizeof in[0]);
    for (k = 0; k < n; k++) {
        short got = TUROK_F2S16(in[k]), want = ref(in[k]), direct = (short) in[k];
        if (got != want) { printf("MISMATCH %.1f: TUROK_F2S16=%d want %d\n", (double) in[k], got, want); bad++; }
        if (direct != want) sat++;
    }
    printf("direct (short) cast differs from the N64 result on %d of %d values here\n", sat, n);
    return bad != 0;
}
EOF
ok=1
for opt in -O0 -O1; do
	if ! gcc -m32 $opt -Iport/include "$T/t.c" -o "$T/t$opt" 2> "$T/cc.log"; then echo "FAIL: compile $opt"; cat "$T/cc.log"; ok=0; continue; fi
	"$T/t$opt" || ok=0
done
rm -rf "$T"
[ $ok = 1 ] && echo "test_f2s16: PASS" || { echo "test_f2s16: FAIL"; exit 1; }
