#!/bin/bash
# make_ground_pack.sh - the build step for the optional ground-detail mask pack (tools/build.sh, Makefile.3ds).
#
#   tools/ground/make_ground_pack.sh <baserom.us.v12.z64> <out/grass_masks.pak> [report-dir]
#
# Every level of the cart, baked from the given ROM with no manual step: a headless host build (GFX=egl, developer
# build) loads each level and tours it (every grid section, every static instance: port/host/grass_bake.c), one
# process per level in parallel; tools/ground/build_ground_pack.py merges the levels into the pack and, with a
# report dir, writes the coverage and the water tables. Deterministic: the same ROM and tree give the same bytes.
# The pack is derived from the user's ROM: a build artifact, never committed (a release MAY carry it: Makefile.3ds
# TUROK_GROUNDPACK=1). A missing input (ROM, the i386 EGL build) is not an error: the step says so, removes any old
# pack and exits 0, and the game draws the ground detail without masks. A failure of the bake itself is an error.
#
# Environment: TUROK_BAKE_BIN=<turok> use this GFX=egl developer host build instead of building one; JOBS=<n>
# parallel levels (default: the CPU count); FORCE=1 bake even when the cached pack matches; KEEP_GRB=<dir> keep the
# per-level intermediates there (ROM-derived like the pack: never commit them).
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
ROM=${1:-} OUT=${2:?usage: $0 <rom> <out.pak> [report-dir]} REPORT=${3:-}
skip() { echo "[groundpack] NOT BUILT: $1 - the ground detail draws without masks"; rm -f "$OUT" "$OUT.stamp"; exit 0; }
[ -f "$ROM" ] || skip "ROM $ROM not found"
ROM="$(cd "$(dirname "$ROM")" && pwd)/$(basename "$ROM")"
python3 -I -c 'import zlib' 2>/dev/null || skip "python3 is needed"
mkdir -p "$(dirname "$OUT")"
OUT="$(cd "$(dirname "$OUT")" && pwd)/$(basename "$OUT")"

# The cache key: the ROM and every file the bake's result depends on beyond the engine's own asset decode (the
# bake, the ground detail module, the packer, the level list); a change anywhere else that alters a level's meshes
# would change the engine too, so `FORCE=1` after an engine change that touches geometry.
KEY=$( { sha256sum "$ROM" | cut -d' ' -f1; cd "$ROOT" && cat port/host/grass_bake.c port/include/turok_grassbake.h \
	port/src/effects/fx_ground.c port/src/effects/grass_mesh.c port/src/effects/grass_masks.c port/src/effects/grass.h src/PR/tengine/scene.c tools/ground/build_ground_pack.py tools/ground/make_ground_pack.sh \
	tools/tex_census_warps.txt | sha256sum | cut -d' ' -f1; } | sha256sum | cut -d' ' -f1)
if [ "${FORCE:-0}" != 1 ] && [ -s "$OUT" ] && [ "$(cat "$OUT.stamp" 2>/dev/null)" = "$KEY" ]; then
	echo "[groundpack] up to date: $OUT ($(stat -c %s "$OUT") bytes)"; exit 0
fi

TMP="$(mktemp -d "${TMPDIR:-/tmp}/turok_ground.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
BIN=${TUROK_BAKE_BIN:-}
if [ -z "$BIN" ]; then
	echo "[groundpack] building the headless host binary the bake runs (GFX=egl, developer build; a few minutes)..."
	( cd "$ROOT" && env -u TUROK_HD_SRC TUROK_N64PACK=0 TUROK_DEV=1 GFX=egl TUROK_OUT="$TMP/bin" tools/build_port.sh ) \
		> "$TMP/build.log" 2>&1 || { tail -5 "$TMP/build.log"; skip "the GFX=egl host build failed (i386 EGL/GBM: tools/setup.py)"; }
	BIN="$TMP/bin/turok"
fi
[ -x "$BIN" ] || skip "no host binary at $BIN"

# one warp per cart level (the engine's warp table: tools/tex_census_warps.txt, "warp level"): the first one listed,
# else (when the bake reports the level was never reached) the level is retried with its next warp below
awk '!/^#/ && NF >= 2 && !seen[$2]++ { print $2, $1 }' "$ROOT/tools/tex_census_warps.txt" | sort -n > "$TMP/levels"
NLEV=$(wc -l < "$TMP/levels")
mkdir -p "$TMP/grb" "$TMP/log" "$TMP/run"
printf 'drawdist 1.0000\nhdtex 0\nfx_water 1\nfx_ground 1\n' > "$TMP/run/bake.cfg"
echo "[groundpack] baking $NLEV levels from $(basename "$ROM") (${JOBS:-$(nproc)} at a time)..."
bake_one() {   # level warp
	( cd "$TMP/run" && env -u DISPLAY -u TUROK_HD_SRC TUROK_CFG="$TMP/run/bake.cfg" TUROK_ROM="$ROM" TUROK_WARP="$2" \
		TUROK_WIN_W=400 TUROK_WIN_H=240 TUROK_FPS=0 TUROK_TICK_FPS=0 TUROK_MAX_FRAMES=40000 \
		TUROK_GRASS_BAKE="$TMP/grb/$1.grb@$1" timeout 900 "$BIN" > "$TMP/log/$1.log" 2>&1 )
	echo "$1 $2 $?" >> "$TMP/rc"
}
export -f bake_one; export TMP ROM BIN
xargs -P "${JOBS:-$(nproc)}" -L 1 bash -c 'bake_one "$0" "$1"' < "$TMP/levels"

# Every level either wrote its file or is listed with the reason (no environment pass: a cinematic or menu level
# that never draws a level; a crash or a timeout is a FAILURE of the bake).
fail=0
: > "$TMP/skipped"
while read -r lv warp; do
	rc=$(awk -v l="$lv" '$1 == l { print $3 }' "$TMP/rc")
	if [ -s "$TMP/grb/$lv.grb" ]; then continue; fi
	if [ "$rc" = 0 ] && ! grep -q "touring" "$TMP/log/$lv.log"; then
		# the warp did not reach the level (or reaches it without drawing one): try the level's other warps
		for w2 in $(awk -v l="$lv" -v w="$warp" '!/^#/ && $2 == l && $1 != w { print $1 }' "$ROOT/tools/tex_census_warps.txt"); do
			bake_one "$lv" "$w2"
			[ -s "$TMP/grb/$lv.grb" ] && { echo "$lv $w2" >> "$TMP/levels.alt"; break; }
		done
		[ -s "$TMP/grb/$lv.grb" ] && continue
		echo "$lv	$warp	never drew a level environment before the frame limit, from any of its warps" >> "$TMP/skipped"
	else
		echo "$lv	$warp	FAILED rc=$rc: $(grep -a -m1 -i 'fatal\|segv\|fault\|error' "$TMP/log/$lv.log" | cut -c1-120)" >> "$TMP/skipped"
		fail=1
	fi
done < "$TMP/levels"
[ ! -s "$TMP/skipped" ] || { echo "[groundpack] levels not baked:"; sed 's/^/    /' "$TMP/skipped"; }
[ "$fail" = 0 ] || { echo "[groundpack] FAILED: a level's bake crashed or timed out (logs: kept in ${REPORT:-<no report dir>})" >&2
	[ -z "$REPORT" ] || { mkdir -p "$REPORT"; cp -r "$TMP/log" "$REPORT/"; }; exit 1; }
python3 -I "$ROOT/tools/ground/build_ground_pack.py" --rom "$ROM" --in "$TMP/grb" --out "$OUT" \
	--warps <(cat "$TMP/levels.alt" "$TMP/levels" 2>/dev/null | awk '!seen[$1]++ { print $1, $2 }') ${REPORT:+--report "$REPORT"} \
	|| { echo "[groundpack] FAILED: tools/ground/build_ground_pack.py" >&2; exit 1; }
if [ -n "$REPORT" ]; then
	cp "$TMP/skipped" "$REPORT/skipped.tsv"
	grep -h "^\[grassbake\]" "$TMP"/log/*.log > "$REPORT/bake_log.txt" || true
fi
[ -z "${KEEP_GRB:-}" ] || { mkdir -p "$KEEP_GRB" && cp "$TMP"/grb/*.grb "$KEEP_GRB"/; }
echo "$KEY" > "$OUT.stamp"
echo "[groundpack] BUILT: $OUT ($(stat -c %s "$OUT") bytes)"
