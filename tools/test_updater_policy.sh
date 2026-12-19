#!/usr/bin/env bash
# test_updater_policy.sh -- the 3DS self-updater's version compare, manifest parser and offer policy, on the host.
#
#   1. the library's own tests (third_party/3ds-updater/tests: a captured forsaken3ds response), unchanged;
#   2. tools/updater_test/test_policy_turok.cpp on a captured turok3ds-port response (fixtures/);
#   3. Makefile.3ds's CIA title-version scheme: RELEASE_VERSION 2.<n>.0 -> title version 2.0.<n> is strictly
#      increasing over n = 1..15 and above the published 2.1.0 CIA's 2.0.0 (raw 2048); 2.n.1 and 2.16.0 are
#      refused by release-version-check.
# Both C++ tests run under ASan + UBSan. Prints "test_updater_policy: PASS" on success.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
ROOT=$PWD
LIB=$ROOT/third_party/3ds-updater
[ -f "$LIB/src/updater_policy.h" ] || { echo "test_updater_policy: FAIL (submodule not checked out: git submodule update --init third_party/3ds-updater)"; exit 1; }
OUT=$(mktemp -d /tmp/turok_updpol.XXXXXX)
trap 'rm -rf "$OUT"' EXIT
CXX=${CXX:-g++}
FLAGS="-std=gnu++17 -O1 -g -Wall -Wextra -fno-exceptions -fno-rtti -fsanitize=address,undefined -fno-sanitize-recover=all"

$CXX $FLAGS -I"$LIB/src" -o "$OUT/test_policy" "$LIB/tests/test_policy.cpp"
(cd "$LIB/tests" && "$OUT/test_policy" fixtures) > "$OUT/lib.log" 2>&1 || { cat "$OUT/lib.log"; echo "test_updater_policy: FAIL (library tests)"; exit 1; }
grep -q 'FAIL' "$OUT/lib.log" && { cat "$OUT/lib.log"; echo "test_updater_policy: FAIL (library tests)"; exit 1; }
echo "library tests: $(grep -c '  ok ' "$OUT/lib.log") checks ok"

$CXX $FLAGS -I"$LIB/src" -o "$OUT/test_policy_turok" tools/updater_test/test_policy_turok.cpp
"$OUT/test_policy_turok" tools/updater_test/fixtures > "$OUT/turok.log" 2>&1 || { cat "$OUT/turok.log"; echo "test_updater_policy: FAIL (turok3ds-port fixture)"; exit 1; }
echo "turok3ds-port fixture: $(grep -c '  ok ' "$OUT/turok.log") checks ok"

export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro} DEVKITARM=${DEVKITARM:-/opt/devkitpro/devkitARM}
prev=2048   # the published 2.1.0 CIA (archive.org turok3ds-port, 2026-12-18): title version 2.0.0
for n in $(seq 1 15); do
	line=$(make -s -f Makefile.3ds RELEASE_VERSION=2.$n.0 TUROK_UPDATER=0 release-version-check 2>&1)
	raw=$(printf '%s\n' "$line" | sed -n 's/.*(raw \([0-9]*\)).*/\1/p')
	[ -n "$raw" ] && [ "$raw" -gt "$prev" ] || { echo "$line"; echo "test_updater_policy: FAIL (2.$n.0 -> title raw '$raw', not above $prev)"; exit 1; }
	prev=$raw
done
for bad in 2.2.1 2.16.0; do
	if make -s -f Makefile.3ds RELEASE_VERSION=$bad TUROK_UPDATER=0 release-version-check > "$OUT/bad.log" 2>&1; then
		echo "test_updater_policy: FAIL (release-version-check accepted $bad)"; exit 1
	fi
done
echo "title versions: 2.1.0..2.15.0 -> raw 2049..$prev, strictly increasing, all above 2048; 2.2.1 and 2.16.0 refused"
echo "test_updater_policy: PASS"
