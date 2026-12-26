#!/usr/bin/env bash
# build.sh - build the game and its asset packs in one command.
#
#   tools/build.sh                 PC + 3DS (.3dsx and an SD-card folder), with every pack it can make
#   tools/build.sh pc              the PC build only          -> build_pc/turok
#   tools/build.sh 3ds             the 3DS .3dsx only         -> build_3ds/sdcard/3ds/turok/  (copy to the SD card)
#   tools/build.sh release         the self-contained CIA + .3dsx (make -f Makefile.3ds release)
#   tools/build.sh packs           the asset packs only       -> build_packs/
#   tools/build.sh all             pc + release: everything there is, from the ROM (and iddqd.zip) to the CIA
#
# Stages (each prints what it did or why it skipped):
#   1 prerequisites   tools/setup.py --for <target>; stops here with the fix if something required is missing
#   2 HD source       tools/hd/fetch_iddqd.sh finds and verifies the iDDQD zip (TUROK_HD_SRC, ~/.cache/turok_hd,
#                     ./iddqd.zip, ~/Downloads). Not found = "N64 textures only", the build goes on
#   3 voice pack      voicepack/voices.pak from your ROM (tools/release_voicepack.sh): the 3DS DSP plays from it
#   4 asset packs     build_packs/new_models.pak and new_models_3ds.pak (the new models, sculpted from the ROM's own by
#                     Blender without a display, tools/hd_enemies/make_model_pack.sh; kept in ~/.cache/turok_models),
#                     build_packs/n64_textures.pak (baked N64 textures, tools/hd/make_n64_pack.sh),
#                     build_packs/hd_textures.pak (tools/hd/make_hd_pack.sh), build_packs/grass_masks.pak (the
#                     ground detail's baked masks: every level toured by a headless host build,
#                     tools/ground/make_ground_pack.sh; about 2 minutes, cached after) and build_packs/water_cubes.pak
#                     (the water reflection cubes, tools/make_water_pack.sh; the PC's, 128x128 faces by default) with
#                     build_packs/water_cubes_3ds.pak (the same cubes cut to the 64x64 faces the 3DS loads, about a
#                     quarter of the size), all from your ROM; with TUROK_GERMAN_SRC=<robotsde.kpf> also
#                     build_packs/german.pak (the German version, tools/german/make_german_pack.sh; seconds)
#   5 PC              tools/build_port.sh into build_pc/, packs and a link to the ROM beside the binary
#   6 3DS             make -f Makefile.3ds; the dev .3dsx plus ROM, voice pack and packs in an SD-card folder;
#                     or, for `release`, the CIA and .3dsx with all of them inside (what could not be made is named and
#                     left out: the game runs without any of the packs)
#
# Switches (environment): MODELS=0 no new models; N64PACK=0 no baked N64 pack (N64PACK=1 puts it into a release too: the
# published one decodes those textures at run time); GROUND=0 no ground-detail masks; HD=0 no HD pack even when
# the zip is found; WATERPACK=0 no water cubes (the medium water setting then reflects the sky); WATERPACK_TOP=256
# larger cube faces for the PC (the 3DS copy stays 64);
# TUROK_GERMAN_SRC=<robotsde.kpf> the mod with the German cart's robots (default: ./robotsde.kpf if it is there);
# TUROK_HD_SRC=<iddqd.zip> use this zip; PC_OUT=<dir> PC build dir (default build_pc); JOBS=<n> make -j.
#
# The packs and the voice pack are made from your ROM and (HD) from third-party art: they are for your own use.
# Never commit them.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$PWD

TARGETS=("$@")
[ ${#TARGETS[@]} -gt 0 ] || TARGETS=(pc 3ds)
[ "${TARGETS[*]}" != all ] || TARGETS=(pc release)
want() { local t; for t in "${TARGETS[@]}"; do [ "$t" = "$1" ] && return 0; done; return 1; }
for t in "${TARGETS[@]}"; do
	case "$t" in pc|3ds|release|packs) ;; -h|--help) sed -n '2,/^set -euo/p' "$0" | sed -e '/^set -euo/d' -e 's/^# \{0,1\}//'; exit 0 ;;
	*) echo "build.sh: unknown target '$t' (pc, 3ds, release, packs, or all by itself; --help)" >&2; exit 2 ;; esac
done

export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
export DEVKITARM=${DEVKITARM:-$DEVKITPRO/devkitARM}
export PATH="$DEVKITPRO/tools/bin:$DEVKITARM/bin:$PATH"
JOBS=${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}
PC_OUT=${PC_OUT:-$ROOT/build_pc}
PACKS=$ROOT/build_packs
ROM=$ROOT/baserom.us.v12.z64
LOGS=$ROOT/build_logs
mkdir -p "$LOGS"
T0=$(date +%s)
stage() { echo; echo "==== [$1] $2  (+$(( $(date +%s) - T0 ))s)"; }

# 1 ------------------------------------------------------------------------------------------------------------
stage 1/6 "prerequisites"
CHECKED=" "
for t in "${TARGETS[@]}"; do
	chk=$t; [ "$chk" = packs ] && chk=pc          # the packs need the host gcc -m32 (texset_dump), tex3ds, numpy
	case "$CHECKED" in *" $chk "*) continue ;; esac
	CHECKED="$CHECKED$chk "
	if ! python3 tools/setup.py --for "$chk" > "$LOGS/setup_$chk.log" 2>&1; then
		cat "$LOGS/setup_$chk.log"
		echo; echo "[build] stopped: install what is marked * above, then run tools/build.sh again."
		exit 1
	fi
	grep -E '^READY' "$LOGS/setup_$chk.log" | sed 's/^/[build] /' || true
done
grep -E 'baserom' "$LOGS/setup_$chk.log" | sed 's/^ */[build] /' || true

# 2 ------------------------------------------------------------------------------------------------------------
stage 2/6 "HD texture source (optional)"
HD_SRC=""
if [ "${HD:-1}" = 0 ]; then
	echo "[build] HD=0: N64 textures only"
elif HD_SRC=$(tools/hd/fetch_iddqd.sh --print-path 2> "$LOGS/fetch_iddqd.log"); then
	echo "[build] iDDQD pack: $HD_SRC (SHA-256 verified)"
else
	rc=$?
	HD_SRC=""
	if [ $rc = 3 ]; then cat "$LOGS/fetch_iddqd.log"; echo "[build] the HD pack is skipped: N64 textures only"
	else echo "[build] no iDDQD zip found: N64 textures only (tools/hd/fetch_iddqd.sh prints how to get it)"; fi
fi

# 3 ------------------------------------------------------------------------------------------------------------
stage 3/6 "voice pack"
if want 3ds || want release; then
	[ -s voicepack/voices.pak ] || echo "[build] voicepack/voices.pak: building it once from your ROM (a headless host binary reads the sound banks; a few minutes)..."
	if ! tools/release_voicepack.sh > "$LOGS/voicepack.log" 2>&1; then
		tail -20 "$LOGS/voicepack.log"; echo "[build] FAILED: voice pack (log: $LOGS/voicepack.log)"; exit 1
	fi
	grep -E '^\[voicepack\] (using|built)' "$LOGS/voicepack.log" || true
else
	echo "[build] not needed for: ${TARGETS[*]} (the PC mixes in software)"
fi

# 4 ------------------------------------------------------------------------------------------------------------
stage 4/6 "asset packs"
mkdir -p "$PACKS"
if [ "${MODELS:-1}" = 1 ]; then
	echo "[build] new models (Blender builds 45 of them from your ROM; about half an hour the first time, kept after)..."
	tools/hd_enemies/make_model_pack.sh "$ROM" "$PACKS/new_models.pak" "$PACKS/new_models_3ds.pak" 2>&1 \
		| tee "$LOGS/modelpack.log" | grep -E '^\[modelpack\] ([0-9]+ models|BUILT|NOT BUILT|up to date|FAILED|.*FAILED)' || true
	! grep -q '^\[modelpack\] FAILED' "$LOGS/modelpack.log" || { echo "[build] FAILED: the new models (log: $LOGS/modelpack.log; MODELS=0 goes on without them)"; exit 1; }
else
	rm -f "$PACKS/new_models.pak" "$PACKS/new_models_3ds.pak" "$PACKS/new_models.pak.stamp"; echo "[build] MODELS=0: the original models"
fi
if want pc || want 3ds || want packs; then
	if [ "${N64PACK:-1}" = 1 ]; then
		echo "[build] baked N64 textures (every cart texture pre-converted; a few minutes the first time)..."
		tools/hd/make_n64_pack.sh "$ROM" "$PACKS/n64_textures.pak" "$PACKS/n64_textures.report.tsv" 2>&1 \
			| tee "$LOGS/n64pack.log" | grep -E '^\[n64pack\]' || true
	else
		rm -f "$PACKS/n64_textures.pak"; echo "[build] N64PACK=0: no baked N64 pack (textures decode at run time)"
	fi
	if [ -n "$HD_SRC" ]; then
		echo "[build] HD textures from the iDDQD pack (the first build encodes about 525 textures: around 25 minutes; cached after)..."
		tools/hd/make_hd_pack.sh "$HD_SRC" "$ROM" "$PACKS/hd_textures.pak" 2>&1 \
			| tee "$LOGS/hdpack.log" | grep -E '^\[hdpack\]' || true
	else
		rm -f "$PACKS/hd_textures.pak"; echo "[build] no HD pack: N64 textures only"
	fi
	tools/german/make_german_pack.sh "${TUROK_GERMAN_SRC:-$ROOT/robotsde.kpf}" "$ROM" "$PACKS/german.pak"
	if [ "${GROUND:-1}" = 1 ]; then
		echo "[build] ground-detail masks (a headless host build tours every level of your ROM; about 2 minutes the first time)..."
		tools/ground/make_ground_pack.sh "$ROM" "$PACKS/grass_masks.pak" "$PACKS/grass_masks.report" 2>&1 \
			| tee "$LOGS/groundpack.log" | grep -E '^\[groundpack\] (BUILT|NOT BUILT|up to date|FAILED)' || true
	else
		rm -f "$PACKS/grass_masks.pak"; echo "[build] GROUND=0: no ground-detail masks (the ground detail draws without them)"
	fi
	if [ "${WATERPACK:-1}" = 1 ]; then
		echo "[build] water reflection cubes (the PC renderer bakes every water cell from your ROM; ~1 hour the first time, kept after)..."
		tools/make_water_pack.sh "$ROM" "$PACKS/water_cubes.pak" 2>&1 \
			| tee "$LOGS/waterpack.log" | grep -E '^\[waterpack\] (using|BUILT|NOT BUILT|FAILED|wrote)' || true
		if [ -s "$PACKS/water_cubes.pak" ]; then
			python3 -I tools/water_pack_cap.py "$PACKS/water_cubes.pak" "$PACKS/water_cubes_3ds.pak" 64
		else
			rm -f "$PACKS/water_cubes_3ds.pak"
		fi
	else
		rm -f "$PACKS/water_cubes.pak" "$PACKS/water_cubes_3ds.pak"; echo "[build] WATERPACK=0: no water cubes (the medium water setting reflects the sky)"
	fi
	[ -s "$PACKS/n64_textures.pak" ] || [ "${N64PACK:-1}" = 0 ] || echo "[build] WARNING: n64_textures.pak was not made (see $LOGS/n64pack.log)"
	[ -s "$PACKS/hd_textures.pak" ] || [ -z "$HD_SRC" ] || echo "[build] WARNING: hd_textures.pak was not made (see $LOGS/hdpack.log)"
else
	echo "[build] release: the Makefile builds and bundles the packs itself"
fi

# 5 ------------------------------------------------------------------------------------------------------------
stage 5/6 "PC build"
if want pc; then
	echo "[build] tools/build_port.sh -> $PC_OUT (log: $LOGS/pc.log)"
	# the packs come from stage 4: build_port.sh must not make its own (TUROK_HD_SRC may be exported)
	env -u TUROK_HD_SRC TUROK_N64PACK=0 GFX="${GFX:-sdl2}" TUROK_OUT="$PC_OUT" tools/build_port.sh release > "$LOGS/pc.log" 2>&1 \
		|| { tail -20 "$LOGS/pc.log"; echo "[build] FAILED: PC build"; exit 1; }
	for p in new_models.pak german.pak n64_textures.pak hd_textures.pak grass_masks.pak water_cubes.pak; do
		if [ -s "$PACKS/$p" ]; then cp -f "$PACKS/$p" "$PC_OUT/$p"; else rm -f "$PC_OUT/$p"; fi
	done
	ln -sf "$ROM" "$PC_OUT/baserom.us.v12.z64"
	# The launcher: runs the game in its own directory (settings, saves and the crash log land there) on SDL's X11
	# driver (its Wayland driver crashes creating the GL window on some desktops; XWayland works).
	cat > "$PC_OUT/turok.sh" <<'LAUNCH'
#!/bin/sh
cd "$(dirname "$0")" || exit 1
SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-x11} exec ./turok "$@"
LAUNCH
	chmod +x "$PC_OUT/turok.sh"
	echo "[build] PC: $PC_OUT/turok.sh to play  (packs: $(cd "$PC_OUT" && ls new_models.pak german.pak n64_textures.pak hd_textures.pak grass_masks.pak water_cubes.pak 2>/dev/null | tr '\n' ' '))"
else
	echo "[build] skipped"
fi

# 6 ------------------------------------------------------------------------------------------------------------
stage 6/6 "3DS build"
if want release; then
	echo "[build] make -f Makefile.3ds release (log: $LOGS/release.log)"
	# the packs this release must hold: a switched-off or missing input takes its pack off the list, a failed one stops it
	MUST=""
	[ "${GROUND:-1}" = 0 ] || MUST="$MUST grass_masks.pak"
	[ "${WATERPACK:-1}" = 0 ] || MUST="$MUST water_cubes.pak"
	if [ -s "$PACKS/new_models_3ds.pak" ]; then MUST="$MUST new_models.pak"; else echo "[build] without the new models"; fi
	tools/german/make_german_pack.sh "${TUROK_GERMAN_SRC:-$ROOT/robotsde.kpf}" "$ROM" "$PACKS/german.pak"
	if [ -s "$PACKS/german.pak" ]; then MUST="$MUST german.pak"; else echo "[build] without the german version"; fi
	if [ -n "$HD_SRC" ]; then MUST="$MUST hd_textures.pak"; else echo "[build] without the HD textures"; fi
	make -f Makefile.3ds -j"$JOBS" release TUROK_N64PACK="${N64PACK:-0}" TUROK_GROUNDPACK="${GROUND:-1}" TUROK_HD_SRC="$HD_SRC" \
		TUROK_WATERPACK="${WATERPACK:-1}" MODEL_PACK="$PACKS/new_models_3ds.pak" GERMAN_PACK="$PACKS/german.pak" RELEASE_PACKS="$MUST" > "$LOGS/release.log" 2>&1 \
		|| { tail -25 "$LOGS/release.log"; echo "[build] FAILED: 3DS release"; exit 1; }
	grep -E '^\[release\] (textures|version)' "$LOGS/release.log" || true
	echo "[build] 3DS: build_3ds/turok.cia (install with FBI) and build_3ds/turok.3dsx (Homebrew Launcher)"
	echo "[build] it carries your ROM and what was made from it: for your own console"
elif want 3ds; then
	echo "[build] make -f Makefile.3ds (log: $LOGS/3ds.log)"
	make -f Makefile.3ds -j"$JOBS" > "$LOGS/3ds.log" 2>&1 \
		|| { tail -25 "$LOGS/3ds.log"; echo "[build] FAILED: 3DS build"; exit 1; }
	SD=$ROOT/build_3ds/sdcard/3ds/turok
	rm -rf "$ROOT/build_3ds/sdcard"; mkdir -p "$SD"
	cp -f build_3ds/turok.3dsx "$ROM" "$SD/"
	[ ! -s voicepack/voices.pak ] || cp -f voicepack/voices.pak "$SD/"
	for p in german.pak n64_textures.pak hd_textures.pak grass_masks.pak; do [ ! -s "$PACKS/$p" ] || cp -f "$PACKS/$p" "$SD/"; done
	# the 3DS reads only the 64x64 water faces: its copy is the capped pack, under the name the game opens
	[ ! -s "$PACKS/water_cubes_3ds.pak" ] || cp -f "$PACKS/water_cubes_3ds.pak" "$SD/water_cubes.pak"
	[ ! -s "$PACKS/new_models_3ds.pak" ] || cp -f "$PACKS/new_models_3ds.pak" "$SD/new_models.pak"
	echo "[build] 3DS: copy the CONTENTS of build_3ds/sdcard/ to the root of the SD card:"
	(cd "$ROOT/build_3ds/sdcard" && find . -type f | sed 's|^\./|          sdmc:/|' | sort)
else
	echo "[build] skipped"
fi

echo; echo "[build] done in $(( $(date +%s) - T0 ))s. Logs: $LOGS/"
