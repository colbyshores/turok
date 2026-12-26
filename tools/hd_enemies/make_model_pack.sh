#!/bin/bash
# make_model_pack.sh - the build step for the new models (tools/build.sh stage 4; `new_models 1` in turok.cfg).
#
#   tools/hd_enemies/make_model_pack.sh <baserom.us.v12.z64> <out/new_models.pak> <out/new_models_3ds.pak>
#
# From your ROM to both packs with no manual step: the cart's actors and textures are dumped (host C, -m32), Blender builds
# every look of looks.py with no display (weld, sculpt, weigh, reduce, unwrap, bake), and pack_models.py packs them: the PC's
# levels in the first file, the 3DS's in the second, which the game opens under the name new_models.pak. Nothing third-party
# is in them; they are derived from your ROM: build artifacts, never committed.
# A missing input (ROM, Blender, tex3ds, pip) is not an error: the step says so, removes old packs and exits 0, and the game
# draws the original models. A failure of the build itself is an error.
#
# ROBOTS_KPF=<robotsde.kpf> adds the robots of the German version (robots.py; numpy only, no Blender), ROBOT_ENLARGED=<dir> their
# original pictures enlarged 4 times, if you have them.
#
# Every look is kept in the cache until the ROM or a pipeline script changes, so an interrupted run goes on where it stopped.
# Environment: MODEL_JOBS=<n> looks at a time (default: a third of the CPUs' worth of 6-thread Blenders, at least 1);
# TUROK_MODELS_CACHE=<dir> (default ~/.cache/turok_models); BLENDER=<path>; FORCE=1 rebuilds everything.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$(cd "$HERE/../.." && pwd)"
ROM=${1:-} PC=${2:?usage: $0 <rom> <out/new_models.pak> <out/new_models_3ds.pak>} N3=${3:?usage: $0 <rom> <pc.pak> <3ds.pak>}
skip() { echo "[modelpack] NOT BUILT: $1 - the game draws the original models"; rm -f "$PC" "$N3" "$PC.stamp"; exit 0; }
die()  { echo "[modelpack] FAILED: $1" >&2; exit 1; }
[ -f "$ROM" ] || skip "ROM $ROM not found"
export BLENDER=${BLENDER:-blender}
export TEX3DS=${TEX3DS:-$(command -v tex3ds || echo "${DEVKITPRO:-/opt/devkitpro}/tools/bin/tex3ds")}
SCRIPTS="actor_dump.c build_actor.py build_hand.py bl_actor.py human.py looks.py rom_actor.py tubes.py weld.py"
key() { cat "$@" | sha256sum | cut -c1-16; }
RK=$(key "$ROM"); SK=$(cd "$HERE" && key $SCRIPTS); PK=$RK$SK$(key "$HERE/pack_models.py" "$HERE/../hd/pica_etc1.py")
ROBOTS_KPF=${ROBOTS_KPF:-} BK=
if [ -f "$ROBOTS_KPF" ]; then
	BK=$(cd "$HERE" && key build_robot.py robots.py robots_b.py robot_mesh.py robot_paint.py soft_raster.c soft_raster.py weld.py looks.py human.py ../german/kpf.py "$ROBOTS_KPF")
	PK=$PK$BK
fi
if [ "${FORCE:-0}" != 1 ] && [ -s "$PC" ] && [ -s "$N3" ] && [ "$(cat "$PC.stamp" 2>/dev/null)" = "$PK" ]; then
	echo "[modelpack] up to date: $PC, $N3"; exit 0
fi
command -v "$BLENDER" > /dev/null || skip "Blender not found (sudo apt install blender; 4.0 is what the models were made with)"
[ -x "$TEX3DS" ] || skip "tex3ds not found (devkitPro: 3ds-dev)"
python3 -c 'import numpy, PIL' 2> /dev/null || skip "python3 numpy + Pillow are needed"

CACHE=${TUROK_MODELS_CACHE:-$HOME/.cache/turok_models}
export HD_ENEMIES_DATA="$CACHE/$RK"
[ "${FORCE:-0}" != 1 ] || rm -rf "$HD_ENEMIES_DATA/build" "$HD_ENEMIES_DATA/rom" "$HD_ENEMIES_DATA/tex"
mkdir -p "$HD_ENEMIES_DATA/build" "$HD_ENEMIES_DATA/log" "$(dirname "$PC")" "$(dirname "$N3")" || die "cannot write $CACHE"

# numpy, scipy, scikit-image and Pillow for Blender's own Python, private to this pipeline
V=$("$BLENDER" -b --factory-startup --python-expr 'import sys; print("PYV", "%d.%d" % sys.version_info[:2])' 2> /dev/null | awk '/^PYV/ { print $2 }')
[ -n "$V" ] || skip "$BLENDER does not start"
export HD_ENEMIES_PYLIB=${HD_ENEMIES_PYLIB:-$CACHE/pylib-$V}
if [ ! -f "$HD_ENEMIES_PYLIB/.complete" ] && [ ! -d "$HD_ENEMIES_PYLIB/skimage" ]; then
	echo "[modelpack] fetching numpy, scipy, scikit-image and Pillow for Blender's Python $V (once)..."
	python3 -m pip install -q --target "$HD_ENEMIES_PYLIB" --python-version "$V" --only-binary=:all: numpy scipy scikit-image pillow \
		> "$HD_ENEMIES_DATA/log/pip.log" 2>&1 || { rm -rf "$HD_ENEMIES_PYLIB"; skip "pip could not fetch them (log: $HD_ENEMIES_DATA/log/pip.log)"; }
	touch "$HD_ENEMIES_PYLIB/.complete"
fi

TMP="$(mktemp -d)"; trap 'rm -rf "$TMP"' EXIT
dump() { # name, builder: the cart's data, once per ROM
	[ -f "$HD_ENEMIES_DATA/$1/.complete" ] && return
	rm -rf "$HD_ENEMIES_DATA/$1"; mkdir -p "$HD_ENEMIES_DATA/$1"
	"$2" "$TMP/$1" > "$TMP/$1.log" 2>&1 && "$TMP/$1" "$ROM" "$HD_ENEMIES_DATA/$1" >> "$TMP/$1.log" 2>&1 \
		|| { tail -5 "$TMP/$1.log" >&2; die "reading the cart's $1 data (the host needs gcc -m32: tools/setup.sh)"; }
	touch "$HD_ENEMIES_DATA/$1/.complete"
}
dump rom "$HERE/build_actor_dump.sh"
dump tex "$HERE/../hd/build_texset_dump.sh"

mapfile -t LOOKS < <(sed -n '/^LOOKS = {/,$p' "$HERE/looks.py" | grep -oE "'[a-z_]+': (Human|Cyborg|Creature|Modelled|Turok|Hand)\(" | cut -d"'" -f2)
[ ${#LOOKS[@]} -ge 45 ] || die "looks.py lists only ${#LOOKS[@]} looks"
one() { # one look, unless the cache has it
	local n=$1 d="$HD_ENEMIES_DATA/build/$1" s=build_actor.py t0=$SECONDS
	[ "$(cat "$d/.stamp" 2>/dev/null)" = "$SK" ] && return 0
	case $n in hand_*) s=build_hand.py ;; esac
	rm -rf "$d"
	if "$HERE/blender.sh" "$HERE/$s" "$n" > "$HD_ENEMIES_DATA/log/$n.log" 2>&1 && [ -s "$d/bind.npz" -o -s "$d/close.npz" ]; then
		echo "$SK" > "$d/.stamp"; echo "[modelpack] $n ($((SECONDS - t0)) s)"
	else echo "[modelpack] $n: FAILED (log: $HD_ENEMIES_DATA/log/$n.log)" >&2; return 1; fi
}
export -f one; export HERE SK
J=${MODEL_JOBS:-$(( ($(nproc) + 3) / 6 ))}; [ "$J" -ge 1 ] || J=1
echo "[modelpack] ${#LOOKS[@]} models, $J at a time (kept in $HD_ENEMIES_DATA)..."
printf '%s\n' "${LOOKS[@]}" | xargs -P "$J" -I{} bash -c 'one {}' || die "some models did not build"
if [ -n "$BK" ]; then
	ROBOTS=(robot_blade robot_mace robot)                 # the pack finds the first that fits (robots.py)
	ROBOTS+=(robot_demon robot_walker_blade robot_walker_mace robot_walker robot_longhunter)      # robots_b.py
	if [ "$(cat "$HD_ENEMIES_DATA/build/robot/.stamp" 2>/dev/null)" != "$BK" ]; then
		{ python3 "$HERE/build_robot.py" cart "$ROBOTS_KPF" && python3 "$HERE/build_robot.py" build "${ROBOTS[@]}"; } \
			> "$HD_ENEMIES_DATA/log/robots.log" 2>&1 || die "the robots (log: $HD_ENEMIES_DATA/log/robots.log)"
		echo "$BK" > "$HD_ENEMIES_DATA/build/robot/.stamp"
	fi
	LOOKS+=("${ROBOTS[@]}")
fi
python3 "$HERE/pack_models.py" pc "$PC" "${LOOKS[@]}" > "$TMP/pc.log" 2>&1 || { tail -5 "$TMP/pc.log" >&2; die "packing the PC levels"; }
python3 "$HERE/pack_models.py" 3ds "$N3" "${LOOKS[@]}" > "$TMP/3ds.log" 2>&1 || { tail -5 "$TMP/3ds.log" >&2; die "packing the 3DS levels"; }
echo "$PK" > "$PC.stamp"
echo "[modelpack] BUILT: $PC ($(stat -c %s "$PC") bytes), $N3 ($(stat -c %s "$N3") bytes)"
