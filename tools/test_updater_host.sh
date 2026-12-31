#!/usr/bin/env bash
# test_updater_host.sh -- the 3DS self-updater end to end on the host, against a LOCAL fake archive.org.
#
# Builds Turok's seam (port/src/updater_3ds_host.cpp) + the pinned library (third_party/3ds-updater) + a libctru
# mock (tools/updater_test/mock_3ds.cpp) against the host's libcurl, starts two HTTPS servers on 127.0.0.1
# (tools/updater_test/server.py: one with a certificate from a throwaway test CA that the build trusts in place
# of the 19 public roots, one from a CA it does not trust) and runs tools/updater_test/test_host.cpp: the boot
# check, a check the player walks away from, no network, an untrusted certificate, a full card, a short
# download, a cancelled download, a quit during a download and during the AM write, AM refusing a write, AM
# answering "already installed", the network switch, and a complete download + install + restart. Every
# scenario also checks the updater gave its socket buffer and worker back. Nothing leaves 127.0.0.1; the only
# change to the library's build is the CA header (a test CA instead of the public roots).
#
# Needs: g++, python3, openssl, the host's libcurl (libcurl.so.4), the submodule, devkitPro's curl headers
# (portlibs/3ds/include, the version the 3DS build compiles against). Prints "test_updater_host: PASS".
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
ROOT=$PWD
LIB=$ROOT/third_party/3ds-updater
T=$ROOT/tools/updater_test
CURL_INC=${CURL_INC:-${DEVKITPRO:-/opt/devkitpro}/portlibs/3ds/include}
CURL_SO=${CURL_SO:-$(ls /usr/lib/x86_64-linux-gnu/libcurl.so.4 /usr/lib64/libcurl.so.4 /usr/lib/libcurl.so.4 2>/dev/null | head -n 1)}
fail() { echo "test_updater_host: FAIL ($1)"; exit 1; }
[ -f "$LIB/src/updater_3ds.cpp" ] || fail "submodule not checked out"
[ -f "$CURL_INC/curl/curl.h" ] || fail "no curl headers at $CURL_INC"
[ -n "$CURL_SO" ] || fail "no host libcurl.so.4"
command -v openssl > /dev/null || fail "no openssl"

W=$(mktemp -d /tmp/turok_updhost.XXXXXX)
PIDS=()
cleanup() { for p in "${PIDS[@]}"; do kill "$p" 2> /dev/null || true; done; [ -n "${KEEP:-}" ] || rm -rf "$W"; }
trap cleanup EXIT
mkdir -p "$W/pki" "$W/inc/3ds_updater" "$W/state" "$W/sd"

# --- a test CA the build trusts, and one it does not; a server certificate from each for 127.0.0.1 ---
mkcert() {   # mkcert <name>
	openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -days 2 -subj "/CN=turok updater test $1 CA" \
		-keyout "$W/pki/$1-ca.key" -out "$W/pki/$1-ca.pem" > /dev/null 2>&1 || return 1
	openssl req -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -subj "/CN=127.0.0.1" \
		-keyout "$W/pki/$1.key" -out "$W/pki/$1.csr" > /dev/null 2>&1 || return 1
	printf 'subjectAltName=IP:127.0.0.1\nbasicConstraints=CA:FALSE\nextendedKeyUsage=serverAuth\n' > "$W/pki/$1.ext"
	openssl x509 -req -in "$W/pki/$1.csr" -CA "$W/pki/$1-ca.pem" -CAkey "$W/pki/$1-ca.key" -CAcreateserial \
		-days 2 -extfile "$W/pki/$1.ext" -out "$W/pki/$1.pem" > /dev/null 2>&1
}
mkcert good || fail "openssl could not make the test CA"
mkcert evil || fail "openssl could not make the untrusted CA"
{
	echo '#pragma once'
	echo '/* test_updater_host.sh: the test CA in place of the 19 public roots (host test only) */'
	echo 'static const char UPDATER_CA_BUNDLE_PEM[] ='
	sed 's/.*/"&\\n"/' "$W/pki/good-ca.pem"
	echo ';'
} > "$W/inc/3ds_updater/updater_ca.h"

# --- build: the shadow CA header and the libctru mock come before the library's include/ ---
CXXF="-std=gnu++20 -O1 -g -Wall -Wno-unused-function -fno-exceptions -fno-rtti -pthread -DTHREEDS_UPDATER -DTUROK_UPDATER_HOSTTEST -DPLATFORM_3DS=1 -DTUROK_DEV=0"
# EXTRA_CXXF/EXTRA_LDF: set e.g. EXTRA_CXXF=-fsanitize=address for the ASan pass (the --wrap=malloc
# injector still works: __real_malloc resolves to ASan's malloc).
CXXF="$CXXF ${EXTRA_CXXF:-}"
INC="-I$W/inc -I$T/mock -I$T -I$ROOT/port/include -I$LIB/include -I$LIB/src -I$CURL_INC"
VER="-DTUROK_RELEASE_MAJOR=2 -DTUROK_RELEASE_MINOR=1 -DTUROK_RELEASE_MICRO=0 -DTUROK_RELEASE_VERSION=\"2.1.0\""
g++ $CXXF $INC $VER -o "$W/test_host" "$T/test_host.cpp" "$T/mock_3ds.cpp" "$LIB/src/updater_3ds.cpp" \
	"$ROOT/port/src/updater_3ds_host.cpp" "$CURL_SO" -Wl,--wrap=statvfs -Wl,--wrap=malloc -Wl,--wrap=fclose -Wl,--wrap=fread ${EXTRA_LDF:-} > "$W/build.log" 2>&1 \
	|| { cat "$W/build.log"; fail "build"; }

# --- payload (a stand-in CIA) and the two servers ---
head -c $((2 * 1024 * 1024 + 12345)) /dev/urandom > "$W/payload.cia"
pick_port() { python3 -I -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1]); s.close()'; }
P1=$(pick_port); P2=$(pick_port)
FIX=$T/fixtures/archive_turok3ds-port_2026-12-18.json
python3 -I "$T/server.py" "$P1" "$W/pki/good.pem" "$W/pki/good.key" "$W/state" "$FIX" "$W/payload.cia" 2> "$W/server1.log" &
PIDS+=($!)
python3 -I "$T/server.py" "$P2" "$W/pki/evil.pem" "$W/pki/evil.key" "$W/state" "$FIX" "$W/payload.cia" 2> "$W/server2.log" &
PIDS+=($!)
for _ in $(seq 1 100); do [ -f "$W/state/ready.$P1" ] && [ -f "$W/state/ready.$P2" ] && break; sleep 0.05; done
[ -f "$W/state/ready.$P1" ] && [ -f "$W/state/ready.$P2" ] || { cat "$W"/server*.log; fail "servers did not start"; }

# --- run (each pass gets its own scratch SD): the WHOLE suite at connections 1, 2 and 4, so the
# single-stream path, the shipped default and the maximum parallelism all prove the same outcomes ---
rc_all=0
for CONNS in 1 2 4; do
	mkdir -p "$W/sd$CONNS"
	rm -f "$W/state/requests.log" "$W/state/sent.log"   # the server log is shared between passes; S1 asserts it starts empty
	(cd "$W/sd$CONNS" && TUROK_TEST_CONNECTIONS=$CONNS timeout 300 "$W/test_host" "$P1" "$P2" "$W/state" "$W/payload.cia") > "$W/run$CONNS.log" 2>&1
	rc=$?
	echo "--- connections=$CONNS (rc $rc)"
	grep -E '^connections=|FAIL|^test_updater_host' "$W/run$CONNS.log" || true
	if [ $rc -ne 0 ] || ! grep -q '^test_updater_host: PASS' "$W/run$CONNS.log"; then
		[ -f "$W/sd$CONNS/sdmc:/3ds/turok/updater.log" ] && { echo "--- updater.log (tail)"; tail -60 "$W/sd$CONNS/sdmc:/3ds/turok/updater.log"; }
		tail -80 "$W/run$CONNS.log"
		rc_all=1
	fi
done
[ $rc_all -eq 0 ] && echo "test_updater_host: PASS" || fail "one or more connection levels failed (see logs above)"
