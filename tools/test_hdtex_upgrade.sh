#!/bin/sh
# test_hdtex_upgrade.sh -- every texture in view reaches its pack image whatever the reader's timing
# (tools/test_hdtex_upgrade.c compiles the real port/src/common/08_hdtex.inc twice: PC and fake-3DS). Host only;
# exit 0 = pass.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p "$T/fake3ds" "$T/pc" "$T/n3"
: > "$T/fake3ds/3ds.h"                      # the fake libctru lives in the test itself
CFLAGS="-O2 -g -Wall -Wextra -Wshadow -Wno-unused-function -Wno-unused-parameter -Wno-missing-field-initializers -pthread -I port/include -I port/src"
${CC:-cc} $CFLAGS tools/test_hdtex_upgrade.c -o "$T/up_pc"
${CC:-cc} $CFLAGS -DPLATFORM_3DS -I "$T/fake3ds" tools/test_hdtex_upgrade.c -o "$T/up_3ds"
rc=0
"$T/up_pc" "$T/pc" || rc=1
"$T/up_3ds" "$T/n3" || rc=1
[ $rc -eq 0 ] && echo "test_hdtex_upgrade: PASS" || echo "test_hdtex_upgrade: FAIL"
exit $rc
