#!/usr/bin/env bash
# check_fx_arm_ops.sh B3DS [--table] -- the ARM11 cost census of the graphics per-frame code: the effects, the
# texture packs' main-thread hooks, the texture first-use decode + hash, the second-screen seam and the bottom-screen
# map (CLAUDE.md 9c R2/R3/R4/R6/R11), read from the 3DS build's own objects (arm-none-eabi-objdump), per function:
#   f2i   vcvt/vcvtr to s32/u32 (float -> int)          cmpb  vmrs APSR_nzcv (a float compare driving a branch)
#   libm  bl floorf/ceilf/roundf/sqrtf/sinf/...          idiv  bl __aeabi_idiv/uidiv/(u)ldivmod (runtime divide)
#   f2iz  bl __aeabi_f2iz/d2iz                           f64   any .f64 instruction (a double)
# PER-FRAME functions must count 0 in every column, except a count allowed below, and every allowance must sit
# on a function whose source carries a pin in the 9c grammar (`@vfp-exempt R<id> — reason. measured ...
# Verified ...`). COLD functions (level load, first sight, one-time tables) are listed, not judged.
# The effect functions are noinline so each one is its own symbol here (an inlined static would be counted in
# whatever caller absorbed it). Exit 0 + "check_fx_arm_ops: PASS" when clean.
# Classes: per-frame (judged); per-texture = a texture's first use on the main thread (judged like per-frame:
# it lands inside a frame); reader = the pack reader thread (listed, review only); cold (listed); cold-nof64 =
# load-time code judged on doubles alone (fx_sunlight's re-bake). textload.c's decode helpers are static and get
# inlined into the loader, so that file is also compiled a second time from the build's own command with
# inlining off (an audit object, never linked) and its functions are counted there, one symbol each.
set -u
B3DS="${1:-}"
[ -n "$B3DS" ] && [ -d "$B3DS/obj" ] || { echo "usage: $0 <3DS BUILD dir with obj/>"; echo "check_fx_arm_ops: FAIL (no build)"; exit 2; }
OD="${OBJDUMP:-arm-none-eabi-objdump}"
command -v "$OD" >/dev/null 2>&1 || OD=/opt/devkitpro/devkitARM/bin/arm-none-eabi-objdump
export PATH="${DEVKITARM:-/opt/devkitpro/devkitARM}/bin:${DEVKITPRO:-/opt/devkitpro}/tools/bin:$PATH"
cd "$(dirname "$0")/.."
# the no-inline audit object of textload.c: the build's exact compile line (make -n), output redirected, no deps
AUD="$(mktemp -d)"
trap 'rm -rf "$AUD"' EXIT
TL=src/PR/tengine/textload.c
cmd=$(make -f Makefile.3ds BUILD="$B3DS" -n -W "$TL" "$B3DS/obj/$TL.o" 2>/dev/null | grep -- " -c $TL " | head -1)
if [ -n "$cmd" ]; then
	cmd=$(printf '%s' "$cmd" | sed -E "s# -o [^ ]+# -o $AUD/textload_noinline.o#; s# -MMD| -MP| -MF [^ ]+##g")
	eval "$cmd -fno-inline -fno-inline-functions -fno-inline-small-functions -fno-partial-inlining" > "$AUD/cc.log" 2>&1 \
		|| { cat "$AUD/cc.log"; echo "check_fx_arm_ops: FAIL (the textload.c audit compile)"; exit 1; }
else
	echo "check_fx_arm_ops: FAIL (no compile line for $TL from make -n)"; exit 1
fi
exec python3 -I - "$OD" "$B3DS" "${2:-}" "$AUD/textload_noinline.o" <<'PYEOF'
import glob, re, subprocess, sys
od, b3ds, mode, tl_audit = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
OBJS = {
    **{f + ".o": [f] + sorted(glob.glob("port/src/effects/*.h")) for f in sorted(glob.glob("port/src/effects/*.c") + glob.glob("port/src/effects/c3d/*.c"))},
    "port/src/tgfx_common.c.o": ["port/src/common/07_stage_replay.inc", "port/src/common/08_hdtex.inc", "port/src/common/10_mapview.inc"],
    tl_audit: ["src/PR/tengine/textload.c"],
    "port/src/tgfx_c3d.c.o": ["port/src/c3d/12_fx.inc", "port/src/c3d/02_shader_init.inc",
                              "port/src/c3d/11_dynamic_2d.inc"],
    "port/fast3d/gfx_citro3d.cpp.o": ["port/fast3d/gfx_citro3d.cpp"],
    "src/PR/tengine/sun.c.o": ["src/PR/tengine/sun.c"],
    "src/PR/tengine/map.c.o": ["src/PR/tengine/map.c"],
    "port/src/config.c.o": ["port/src/config.c"],
}
# function -> its source file (for the pin check)
PER_FRAME = {
    # heat warp (effects/fx_heat.c, heat_volume.c)
    "turok_fx_heat_stage": 1, "fxh_build_patches": 1, "fxh_confirm_pools": 1, "fxh_frustum": 1,
    "fxh_chunk_visible": 1, "fxh_fog_fade": 1, "heat_volume_poll": 1, "heat_volume_cull": 1, "heat_volume_draw": 1, "fxh_fog_cut": 1, "fxh_push": 1, "turok_fx_heat_use": 1,
    "turok_fx_heat_end_frame": 1, "turok_fx_heat_particle": 1, "fxh_cull_ranges": 1, "fxh_clock_step": 1, "fxh_pool_levels": 1, "fxh_track": 1, "fxh_emit_patch": 1,
    # the shared seams and the other effects (effects/fx.c, fx_sources, fx_glow, fx_water, shadow_round)
    "turok_fx_gather": 1, "turok_fx_sources_finish": 1, "turok_fx_view_now": 1, "turok_fx_stage_overlays": 1,
    "turok_fx_fog_at": 1,
    "fxsrc_sprite": 1, "turok_fx_sources_any": 1, "turok_fx_build_halos": 1, "turok_fx_halo_mask": 1,
    "fxgb_bright": 1, "fx_census_note": 1,
    "turok_fx_shadow_frame": 1, "turok_fx_shadow_stretch": 1, "turok_fx_water_stage": 1,
    "turok_fx_params": 1, "turok_native_replay_op": 1, "turok_fx_sky_publish": 1, "turok_fx_sky_affine": 1, "turok_fx_end_frame": 1,
    "turok_fx_preset_get": 1,
    # the water's reflection overlay / surface warp (effects/fx_water.c, c3d/water_c3d.c)
    "turok_fx_water_overlays": 1, "turok_fx_water_end_frame": 1, "fxw_assign": 1, "fxw_overlay": 1, "fxw_near_groups": 1, "water_in_view": 1, "water_mirror_share": 1,
    "water_cube_frame": 1, "water_cube_serving": 1, "water_cube_params": 1,
    "fxw_pool_of": 1, "fxw_cell": 1, "fxw_rect_dist": 1, "fxw_group_of": 1, "fxw_join": 1, "fxw_warp_radius": 1,
    "fxw_wants_build": 1, "fxw_runs": 1, "c3d_fx_wrefl_stage": 1, "c3d_fx_wrefl_draws": 1,
    "c3d_fx_wrefl_apply": 1, "c3d_fx_wrefl_ready": 1,
    # its mirror image (gfx_citro3d.cpp): the mirrored projection and clip plane, the pass before the eyes
    "turok_fx_mirror_begin": 1, "turok_fx_mirror_end": 1, "mirror_clip_plane": 1, "mirror_plane_pick": 1, "mirror_rect": 1, "tgfx_mirror_on": 1, "tgfx_mirror_off": 1,
    "drawMirror": 1, "mirrorReady": 1, "gfx_citro3d_mirror_tex": 1,
    # the shaped shadows (effects/fx_shadows.c, gfx_citro3d.cpp)
    "turok_fx_shadow_begin": 1, "turok_fx_shadow_end": 1, "turok_fx_shadow_collect": 1, "turok_fx_stage_shadows": 1, "turok_fx_shadow_end_frame": 1,
    "fx_piece_receives": 1, "fx_piece_pull": 1, "fx_piece_add": 1, "turok_fx_piece_end_frame": 1, "drawOutlines": 1, "silReady": 1, "tgfx_sil_on": 1, "tgfx_sil_off": 1, "c3d_fx_light_ready": 1,
    # the flames' light on the world (effects/fx_lights.c, fx_worldpiece, c3d/worldpiece_c3d)
    "turok_fx_light_collect": 1, "turok_fx_stage_lights": 1, "turok_fx_light_update": 1, "turok_fx_light_end_frame": 1,
    "fx_piece_shines": 1, "turok_fx_grass_floor": 1, "c3d_fx_light_stage": 1, "c3d_fx_light_apply": 1, "c3d_fx_stencil_off": 1,
    # the sun's light shafts (effects/fx_rays.c, gfx_citro3d.cpp)
    "turok_fx_rays_mask": 1, "turok_fx_rays_draw": 1, "fxr_strength": 1, "tgfx_rays_mask": 1, "tgfx_rays_draw": 1, "drawRays": 1, "raysExec": 1,
    "raysState": 1, "raysBlend": 1, "rayQuad": 1, "rayVert": 1,
    # PICA side (c3d/12_fx.inc, effects/c3d/, the copy, the sun probe)
    "c3d_fx_heat_stage": 1, "c3d_fx_heat_apply": 1, "c3d_fx_water_admit": 1, "c3d_fx_water_stage": 1, "c3d_fx_water_apply": 1, "water_sky_tex": 1,
    "c3d_fx_mirror_stage": 1, "c3d_fx_cube_stage": 1, "c3d_fx_flat_shade": 1, "c3d_fx_screen_rows": 1, "c3d_fx_none": 1,
    "c3d_fx_bind0": 1, "c3d_fx_bind1": 1, "c3d_fx_bind2": 1, "c3d_fx_alpha_ref": 1, "c3d_fx_next_shell": 1, "c3d_fx_last_shell": 1,
    "c3d_fx_grass_stage": 1, "c3d_fx_grass_apply": 1, "c3d_fx_grass_draws": 1,
    "c3d_fx_upload": 1, "tgfx_scene_copy_apply": 1, "tgfx_native_stage_scene_copy": 1, "sceneCopyExec": 1, "copyRows": 1,
    "gfx_citro3d_native_scene_copy": 1, "gfx_citro3d_scene_copy_tex": 1, "sunProbeHarvest": 1,
    "gfx_citro3d_native_sun_probe": 1, "gfx_citro3d_sun_probe_take": 1,
    # game side reads (sun.c)
    "turok_fx_game_view": 1, "turok_fx_game_heat_clock": 1, "fxgame_norm": 1,
    # the second screen (turok_gfx.h) and the bottom-screen touch map (map.c, common/10_mapview.inc): staging tag, replay
    # switch, the bottom queue and its replay, the retained picture, the backlight read; the map's driver, its
    # geometry/marker/panel/stage steps and the view, touch and fade arithmetic
    "tgfx_stage_screen": 1, "tgfx_bottom_keep": 1, "tgfx_bottom_taken": 1, "turok_native_replay_screen": 1, "tgfx_c3d_set_screen": 1,
    "gfx_citro3d_set_bottom_recording": 1, "gfx_citro3d_bottom_keep": 1, "gfx_citro3d_bottom_lit": 1,
    "replayBottom": 1, "turok_map_bottom": 1, "CEngineApp__DrawMapBottom": 1, "CEngineApp__DrawBottomScreen": 1,
    "MapBtmGeometry": 1, "MapBtmMarkers": 1, "MapBtmPanel": 1, "MapBtmStage": 1, "MapBtmTri": 1, "MapBtmArrow": 1,
    "MapBtmRing": 1, "mapv_update": 1, "mapv_hit": 1, "mapv_world_mtx": 1, "mapv_to_panel": 1, "mapv_panel_proj": 1,
    "mapv_sincos": 1, "mapv_units_per_px": 1, "mapv_px_per_unit": 1, "mapv_clamp_zoom": 1, "turokMapTouchFeed": 1,
    "turokMapTouchGet": 1, "turokMapTapOpens": 1, "COnScreen__BelowChanged": 1, "COnScreen__DrawBelow": 1,
}
# A texture's first use on the main thread (lands inside the frame that draws it): the pack selection seam and its
# lookups (common/08_hdtex.inc), the identity cache and the decode + content hash (textload.c, audit object).
PER_TEXTURE = {
    "turokHdTexture": 1, "hd_find": 1, "hd_find_set": 1, "hd_hash": 1, "hd_image": 1, "hd_pick_fresh": 1,
    "hd_pick_any": 1, "hd_evict_baked_of": 1, "turokHdFrame": 1, "hd_update_active": 1, "turokHdEnabled": 1,
    "turokHdInstalled": 1, "turokN64PackInstalled": 1, "hd_slot_ptr": 1, "hd_slot_put": 1,
    "turokNativeDecodeTexture": 1, "turokNativeDecodeTexels": 1, "turokNativeTexelHash": 1, "turokPalTexel": 1,
    "turokRgba5551To8888": 1, "turokIa16To8888": 1, "turokScale5to8": 1, "turokSwap16": 1,
    "turokTxidcBucket": 1, "turokTxidcLookup": 1, "turokTxidcStore": 1, "turokTxidcUnlink": 1,
    # the halo mask cache (effects/fx_glow.c): once per texture decode, integer-only
    "turok_fx_tex_created": 1, "fxgm_needs_mask": 1, "turok_fx_sources_tex": 1,
}
# The pack reader thread (common/08_hdtex.inc): off the main thread, listed for review, not judged.
READER = ["hd_worker", "hd_read_one", "hd_load", "hd_skip", "hd_fmt_bits", "hd_slot_take"]
# Load-time code judged on doubles only (R4 applies everywhere): fx_sunlight's per-level re-bake.
COLD_NOF64 = ["turok_sunlight_level", "turok_sunlight_regions", "turok_sunlight_actor", "turok_sunlight_section",
              "turok_sunlight_is_sunlit", "turok_sl_build", "turok_sl_stock"]
COLD = ["fxh_level_update", "fxh_build_pool", "fxh_emit_chunks", "heat_volume_release", "fxh_patch_table",
        "turok_fx_heat_noise_tex", "turok_fx_game_lava",
        "turok_fx_inv_init", "fxl_textures", "fxs_strip",
        # the water's per-level regions and baked maps, and the overlay's tessellation (first sight of a water mesh)
        "fxw_pools_read", "fxw_probes_load", "fxw_level_update", "fxw_group_build", "fxw_section", "fxw_section_cuts", "fxw_level", "fxw_probe_pools", "water_cube_weights",
        "fxw_face_want", "fxw_probe_map", "fxw_map_table", "fxw_mix", "fxw_tri", "fxw_vtx", "fxw_mid",
        "fxw_groups_release", "water_cube_release",
        # the texture packs' open / registration / toggle / teardown (level load, menu, exit)
        "turokHdInit", "hd_open", "hd_register_pack", "turokHdRegisterTextureSets", "turokHdSetEnabled",
        "hd_drop_all", "hd_free_index", "turokHdShutdown", "hd_pool_open", "hd_pool_close",
        # the bottom-screen map's mesh builds (map opened, zoom / style / level changed: MB_CHUNK regions a frame;
        # the reveal delta: up to MB_DELTA_MAX regions, at most every MB_DELTA_FRAMES frames)
        "MapBtmBuildStep", "MapBtmBuildDelta", "MapBtmRegion", "MapBtmGrow", "MapBtmCreate"]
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
    path = o if o.startswith("/") else b3ds + "/obj/" + o
    txt = subprocess.run([od, "-d", "-r", path], capture_output=True, text=True).stdout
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
def klass(fn):
    if fn in PER_FRAME: return "per-frame"
    if fn in PER_TEXTURE: return "per-texture"
    if fn in READER: return "reader"
    if fn in COLD_NOF64: return "cold-nof64"
    return "cold"
print("%-32s %s   %s" % ("function", " ".join("%5s" % c for c in COLS), "class"))
for fn in sorted(set(PER_FRAME) | set(PER_TEXTURE) | set(READER) | set(COLD_NOF64) | set(COLD)):
    if fn not in counts:
        print("%-32s %s   %s" % (fn, " ".join("%5s" % "-" for c in COLS), "inlined or absent (" + klass(fn) + ")")); continue
    c = counts[fn]; cls = klass(fn); note = ""
    if fn in COLD_NOF64 and c["f64"]:
        bad += 1; note = "OVER: f64"
    if fn in PER_FRAME or fn in PER_TEXTURE:
        allow = ALLOW.get(fn, {})
        over = [k for k in COLS if c[k] > allow.get(k, 0)]
        if over: bad += 1; note = "OVER: " + ",".join(over)
        if allow and "@vfp-exempt" not in body(fn): bad += 1; note += " allowance without an @vfp-exempt pin"
        if allow and not over: note = "allowed (pinned)"
    print("%-32s %s   %s %s" % (fn, " ".join("%5d" % c[k] for k in COLS), cls, note))
print("check_fx_arm_ops: " + ("FAIL (%d)" % bad if bad else "PASS"))
sys.exit(1 if bad else 0)
PYEOF
