#!/bin/sh
# test_hdtex_pool.sh -- the texture packs' read buffers allocate nothing per texture (tools/test_hdtex_pool.c compiles the
# real port/src/common/08_hdtex.inc twice: PC and fake-3DS). Host only; exit 0 = pass.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p "$T/fake3ds" "$T/pc" "$T/n3"
: > "$T/fake3ds/3ds.h"                      # the fake libctru lives in the test itself
CFLAGS="-O2 -g -Wall -Wextra -Wshadow -Wno-unused-function -Wno-unused-parameter -Wno-missing-field-initializers -pthread -I port/include -I port/src"
${CC:-cc} $CFLAGS tools/test_hdtex_pool.c -o "$T/pool_pc"
${CC:-cc} $CFLAGS -DPLATFORM_3DS -I "$T/fake3ds" tools/test_hdtex_pool.c -o "$T/pool_3ds"
rc=0
"$T/pool_pc" "$T/pc" || rc=1
"$T/pool_3ds" "$T/n3" || rc=1
"$T/pool_3ds" "$T/n3" wrongcart || rc=1
[ $rc -eq 0 ] && echo "test_hdtex_pool: PASS" || echo "test_hdtex_pool: FAIL"
exit $rc
