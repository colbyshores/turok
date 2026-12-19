#!/usr/bin/env bash
# check_fx_arm_ops.sh B3DS [--table] -- the ARM11 cost census of the graphics-effects per-frame code
# (CLAUDE.md 9c R2/R3/R4/R6/R11), read from the 3DS build's own objects (arm-none-eabi-objdump), per function:
#   f2i   vcvt/vcvtr to s32/u32 (float -> int)          cmpb  vmrs APSR_nzcv (a float compare driving a branch)
#   libm  bl floorf/ceilf/roundf/sqrtf/sinf/...          idiv  bl __aeabi_idiv/uidiv/(u)ldivmod (runtime divide)
#   f2iz  bl __aeabi_f2iz/d2iz                           f64   any .f64 instruction (a double)
# PER-FRAME functions must count 0 in every column, except a count allowed below, and every allowance must sit
# on a function whose source carries a pin in the 9c grammar (`@vfp-exempt R<id> — reason. measured ...
# Verified ...`). COLD functions (level load, first sight, one-time tables) are listed, not judged.
# The effect functions are noinline so each one is its own symbol here (an inlined static would be counted in
# whatever caller absorbed it). Exit 0 + "check_fx_arm_ops: PASS" when clean.
set -u
B3DS="${1:-}"
[ -n "$B3DS" ] && [ -d "$B3DS/obj" ] || { echo "usage: $0 <3DS BUILD dir with obj/>"; echo "check_fx_arm_ops: FAIL (no build)"; exit 2; }
OD="${OBJDUMP:-arm-none-eabi-objdump}"
command -v "$OD" >/dev/null 2>&1 || OD=/opt/devkitpro/devkitARM/bin/arm-none-eabi-objdump
cd "$(dirname "$0")/.."
exec python3 -I - "$OD" "$B3DS" "${2:-}" <<'PYEOF'
import re, subprocess, sys
od, b3ds, mode = sys.argv[1], sys.argv[2], sys.argv[3]
OBJS = {
    "port/src/tgfx_common.c.o": ["port/src/common/08_fx.inc", "port/src/common/09_fxheat.inc",
                                 "port/src/common/07_stage_replay.inc"],
    "port/src/tgfx_c3d.c.o": ["port/src/c3d/12_fx.inc", "port/src/c3d/02_shader_init.inc"],
    "port/fast3d/gfx_citro3d.cpp.o": ["port/fast3d/gfx_citro3d.cpp"],
    "src/PR/tengine/sun.c.o": ["src/PR/tengine/sun.c"],
}
# function -> its source file (for the pin check)
PER_FRAME = {
    # heat warp (common/09_fxheat.inc)
    "turok_fx_heat_stage": 1, "fxh_build_patches": 1, "fxh_confirm_pools": 1, "fxh_frustum": 1,
    "fxh_chunk_visible": 1, "fxh_fog_fade": 1, "fxh_material": 1, "turok_fx_heat_replay": 1,
    "turok_fx_heat_end_frame": 1, "turok_fx_heat_particle": 1,
    # the shared seams and the other effects (common/08_fx.inc)
    "turok_fx_gather": 1, "turok_fx_sources_finish": 1, "turok_fx_view_now": 1, "turok_fx_stage_overlays": 1,
    "turok_fx_build_glow": 1, "turok_fx_build_rays": 1, "turok_fx_quad": 1, "turok_fx_fog_at": 1,
    "turok_fx_shadow_frame": 1, "turok_fx_shadow_stretch": 1, "turok_fx_water_stage": 1,
    "turok_fx_water_replay": 1, "turok_fx_sky_publish": 1, "turok_fx_sky_affine": 1, "turok_fx_end_frame": 1,
    "turok_fx_preset_get": 1,
    # PICA side (c3d/12_fx.inc, the copy, the sun probe)
    "c3d_fx_heat_stage": 1, "c3d_fx_heat_apply": 1, "c3d_fx_water_stage": 1, "c3d_fx_water_apply": 1,
    "c3d_fx_upload": 1, "tgfx_scene_copy_apply": 1, "tgfx_native_stage_scene_copy": 1, "sceneCopyExec": 1, "copyRows": 1,
    "gfx_citro3d_native_scene_copy": 1, "gfx_citro3d_scene_copy_tex": 1, "sunProbeHarvest": 1,
    "gfx_citro3d_native_sun_probe": 1, "gfx_citro3d_sun_probe_take": 1,
    # game side reads (sun.c)
    "turok_fx_game_view": 1, "turok_fx_game_heat_clock": 1, "turok_fx_game_ground": 1, "fxgame_norm": 1,
}
COLD = ["fxh_level_update", "fxh_build_pool", "fxh_emit_chunks", "fxh_release_all", "fxh_patch_table",
        "turok_fx_heat_noise_tex", "turok_fx_dot_tex", "turok_fx_streak_tex", "turok_fx_game_lava",
        "turok_fx_inv_init"]
# Allowances: function -> {column: max}. Each needs an @vfp-exempt pin in the function's source.
ALLOW = {
    # the S12 sun probe's pixel addressing (master code): exact truncation the fixture models, <= 9 points/frame
    "gfx_citro3d_native_sun_probe": {"f2i": 2, "cmpb": 4},
}
LIBM = r"(floorf|ceilf|roundf|lroundf|truncf|sqrtf|sinf|cosf|tanf|atan2f|atanf|powf|expf|logf|fmodf|floor|ceil|sqrt|sin|cos|atan2|pow|fmod)"
IDIV = r"(__aeabi_[iu]div(mod)?|__aeabi_u?ldivmod|__divsi3|__udivsi3|__modsi3|__umodsi3|__divdi3|__udivdi3)"
F2IZ = r"(__aeabi_f2[iu]z|__aeabi_d2[iu]z|__fixsfsi|__fixunssfsi)"
COLS = ["f2i", "cmpb", "libm", "idiv", "f2iz", "f64"]
def demangle(n):
    m = re.match(r"_ZL(\d+)(\w+)", n)
    if m: return m.group(2)[:int(m.group(1))]
    return n.split(".")[0]
counts, srcs = {}, {}
for o, files in OBJS.items():
    txt = subprocess.run([od, "-d", "-r", b3ds + "/obj/" + o], capture_output=True, text=True).stdout
    fn = None
    for l in txt.splitlines():
        m = re.match(r"^[0-9a-f]+ <(.+)>:$", l)
        if m:
            fn = demangle(m.group(1)); counts.setdefault(fn, dict.fromkeys(COLS, 0)); srcs[fn] = files; continue
        if fn is None: continue
        r = re.search(r"R_ARM_(?:CALL|JUMP24)\s+(\S+)", l)
        if r:
            s = r.group(1)
            if re.fullmatch(LIBM, s): counts[fn]["libm"] += 1
            if re.fullmatch(IDIV, s): counts[fn]["idiv"] += 1
            if re.fullmatch(F2IZ, s): counts[fn]["f2iz"] += 1
            continue
        if re.search(r"\bvcvtr?\.[su]32\.f(32|64)\b", l): counts[fn]["f2i"] += 1
        if re.search(r"\bvmrs\s+APSR_nzcv", l): counts[fn]["cmpb"] += 1
        if re.search(r"\.f64\b", l): counts[fn]["f64"] += 1
def body(fn):
    for f in srcs.get(fn, []):
        s = open(f).read()
        m = re.search(r"^[^\n;]*\b" + re.escape(fn) + r"\([^;{]*\)\s*\{", s, re.M)
        if not m: continue
        i, depth = m.end(), 1
        while depth and i < len(s):
            depth += {"{": 1, "}": -1}.get(s[i], 0); i += 1
        return s[m.start():i]
    return ""
bad = 0
print("%-32s %s   %s" % ("function", " ".join("%5s" % c for c in COLS), "class"))
for fn in sorted(set(PER_FRAME) | set(COLD)):
    if fn not in counts:
        print("%-32s %s   %s" % (fn, " ".join("%5s" % "-" for c in COLS), "inlined or absent")); continue
    c = counts[fn]; cls = "cold" if fn in COLD else "per-frame"; note = ""
    if fn in PER_FRAME:
        allow = ALLOW.get(fn, {})
        over = [k for k in COLS if c[k] > allow.get(k, 0)]
        if over: bad += 1; note = "OVER: " + ",".join(over)
        if allow and "@vfp-exempt" not in body(fn): bad += 1; note += " allowance without an @vfp-exempt pin"
        if allow and not over: note = "allowed (pinned)"
    print("%-32s %s   %s %s" % (fn, " ".join("%5d" % c[k] for k in COLS), cls, note))
print("check_fx_arm_ops: " + ("FAIL (%d)" % bad if bad else "PASS"))
sys.exit(1 if bad else 0)
PYEOF
