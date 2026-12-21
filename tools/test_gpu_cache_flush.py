#!/usr/bin/env python3
"""CPU writes to GPU-visible memory must be cache-flushed before the GPU can read them.

The ARM11 D-cache is NOT coherent with the PICA's reads. Every CPU store into linearAlloc memory
that the GPU later fetches - tiled texture images, the streaming vertex buffer - must be cleaned
with C3D_TexFlush / GSPGPU_FlushDataCache before any GPU command can read it. Mandarine does not
emulate the cache, so an unflushed upload renders in the emulator and reads stale bytes (usually
zeros) on the console: the device-measured symptom was grass and heat-noise textures sampling
empty (TDGRASS ON/OFF: 0 pixels different) while every host gate stayed green.

Static gates on the 3DS backend sources (no build needed):
  (a) c3d_tex_upload flushes the image after c3d_tile_rgba8 writes it;
  (b) gfx_citro3d_end_frame flushes the streaming VBO (sVbo, sVboOff bytes) BEFORE the first GPU
      consumption of the frame (replayRange / RenderTargetClear / FrameSplit), because every VBO
      writer runs during the build phase and the replay is the first reader;
  (c) the already-flushing upload paths keep flushing (c3d_tex_upload_hd, tgfx_tex_update, the
      retained-mesh expansion, s_fx_white, s_fx_cube, sWhiteTex) - regression guards;
  (d) the set of functions that write the streaming VBO (vboReserve callers) stays exactly the
      audited set - a new writer must be checked against the end_frame flush before it lands.

--selftest runs the scan on a pre-fix sample and expects the missing flush to be found.
"""
import re, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TEXF = ROOT / "port/src/c3d/03_textures.inc"
GFX = ROOT / "port/fast3d/gfx_citro3d.cpp"
RETAINED = ROOT / "port/src/c3d/09_retained_material.inc"
FX = ROOT / "port/src/c3d/12_fx.inc"

FLUSH = re.compile(r"\b(?:C3D_TexFlush|GSPGPU_FlushDataCache)\s*\(")


def func_body(text, name):
    """Return the brace-matched body of the definition of `name` (between its { and }), or None."""
    for m in re.finditer(r"\b%s\s*\(" % re.escape(name), text):
        # definition: from the '(' find the matching ')', then the next char class must be '{'
        # before any ';' (a declaration ends in ';').
        i = text.index("(", m.start())
        depth, j = 0, i
        while j < len(text):
            if text[j] == "(": depth += 1
            elif text[j] == ")": depth -= 1
            elif depth == 0: break
            j += 1
        rest = text[j + 1:]
        semi = rest.find(";")
        brace = rest.find("{")
        if brace < 0 or (0 <= semi < brace):
            continue   # declaration or call, not a definition
        depth, k = 0, j + 1 + brace
        start = k
        while k < len(text):
            if text[k] == "{": depth += 1
            elif text[k] == "}":
                depth -= 1
                if depth == 0: return text[start + 1:k]
            k += 1
    return None


def check(cond, label, problems):
    if not cond:
        problems.append(label)
    return cond


def flush_after(body, write_pat, label, problems, where="body"):
    """The body must contain a write matching write_pat and a flush AFTER it."""
    w = re.search(write_pat, body)
    if not check(w is not None, "%s: write %s not found (scan broken?)" % (label, write_pat), problems):
        return
    check(FLUSH.search(body, w.end()) is not None,
          "%s: no C3D_TexFlush/GSPGPU_FlushDataCache after the CPU write (%s)" % (label, where), problems)


def main():
    if "--selftest" in sys.argv:
        pre = ("static int c3d_tex_upload(C3dTex *t, const uint32_t *src)\n"
               "{\n    c3d_tile_rgba8(src, (uint32_t *) t->tex.data, w, h, pw, ph);\n"
               "    C3D_TexSetFilter(&t->tex, GPU_LINEAR, GPU_LINEAR);\n    return 1;\n}\n")
        post = pre.replace("C3D_TexSetFilter", "C3D_TexFlush(&t->tex);\n    C3D_TexSetFilter")
        probs = []
        body = func_body(pre, "c3d_tex_upload")
        flush_after(body or "", r"c3d_tile_rgba8\s*\(", "selftest-pre", probs)
        found = len(probs) == 1
        probs2 = []
        flush_after(func_body(post, "c3d_tex_upload") or "", r"c3d_tile_rgba8\s*\(", "selftest-post", probs2)
        ok = found and not probs2
        print("test_gpu_cache_flush --selftest: %s" %
              ("PASS (pre-fix sample flagged, fixed sample clean)" if ok else "FAIL %s %s" % (probs, probs2)))
        return 0 if ok else 1

    problems = []
    tex = TEXF.read_text(errors="replace")
    gfx = GFX.read_text(errors="replace")

    # (a) the RGBA32 upload flushes after tiling.
    body = func_body(tex, "c3d_tex_upload")
    if check(body is not None, "c3d_tex_upload not found in %s" % TEXF.relative_to(ROOT), problems):
        flush_after(body, r"c3d_tile_rgba8\s*\(", "c3d_tex_upload", problems)

    # (b) the streaming VBO is flushed at the head of end_frame, before any GPU consumption.
    body = func_body(gfx, "gfx_citro3d_end_frame")
    if check(body is not None, "gfx_citro3d_end_frame not found in %s" % GFX.relative_to(ROOT), problems):
        fl = re.search(r"GSPGPU_FlushDataCache\s*\(\s*sVbo\b[^)]*sVboOff", body)
        check(fl is not None,
              "gfx_citro3d_end_frame: no GSPGPU_FlushDataCache of sVbo covering sVboOff", problems)
        if fl:
            first_read = min((body.find(x) for x in
                              ("replayRange(", "C3D_RenderTargetClear(", "C3D_FrameSplit(", "C3D_DrawArrays(")
                              if body.find(x) >= 0), default=-1)
            check(0 <= first_read and fl.start() < first_read,
                  "gfx_citro3d_end_frame: the VBO flush must precede the first GPU consumption "
                  "(replayRange / RenderTargetClear / FrameSplit / DrawArrays)", problems)

    # (c) the audited already-flushing paths keep their flushes.
    body = func_body(tex, "c3d_tex_upload_hd")
    if check(body is not None, "c3d_tex_upload_hd not found", problems):
        flush_after(body, r"memcpy\s*\(\s*t->tex\.data", "c3d_tex_upload_hd", problems)
    body = func_body(tex, "tgfx_tex_update")
    if check(body is not None, "tgfx_tex_update not found", problems):
        flush_after(body, r"c3d_tile_rgba8(?:_exact)?\s*\(", "tgfx_tex_update", problems)
    ret = RETAINED.read_text(errors="replace")
    m = re.search(r"c3d_expand\s*\(\s*ne\b.*?GSPGPU_FlushDataCache\s*\(\s*ne\b", ret, re.S)
    check(m is not None, "retained-mesh expansion (09_retained_material.inc): c3d_expand(ne, ...) is not "
                         "followed by GSPGPU_FlushDataCache(ne, ...)", problems)
    fx = FX.read_text(errors="replace")
    for pat, label in ((r"s_fx_white\.data.*?GSPGPU_FlushDataCache\s*\(\s*s_fx_white\.data", "s_fx_white"),
                       (r"C3D_TexFlush\s*\(\s*&s_fx_cube", "s_fx_cube")):
        check(re.search(pat, fx, re.S) is not None, "%s: no cache flush after its CPU fill (12_fx.inc)" % label, problems)
    m = re.search(r"sWhiteTex\.data[^;]*;\s*(?:[^\n]*\n){0,4}\s*GSPGPU_FlushDataCache\s*\(\s*sWhiteTex\.data", gfx) \
        or re.search(r"GSPGPU_FlushDataCache\s*\(\s*sWhiteTex\.data", gfx)
    check(m is not None, "sWhiteTex: no GSPGPU_FlushDataCache after its fill (gfx_citro3d.cpp)", problems)

    # (d) the streaming-VBO writer set stays the audited set: every vboReserve call site must live in
    # one of these functions, all of which run during the build phase (before end_frame's flush).
    KNOWN_VBO_WRITERS = {"native_queue_impl", "gfx_citro3d_native_sun_probe",
                         "gfx_citro3d_clear_framebuffer"}
    spans = []
    for name in ("native_queue_impl", "gfx_citro3d_native_sun_probe", "gfx_citro3d_clear_framebuffer",
                 "vboReserve", "gfx_citro3d_end_frame", "replayRange"):
        m = re.search(r"\b%s\s*\([^;{]*\)\s*\{" % re.escape(name), gfx)
        if not m:
            continue
        open_b = gfx.index("{", m.end() - 1)
        depth, k = 0, open_b
        while k < len(gfx):
            if gfx[k] == "{": depth += 1
            elif gfx[k] == "}":
                depth -= 1
                if depth == 0: break
            k += 1
        spans.append((name, open_b, k))
    writers = set()
    for m in re.finditer(r"\bvboReserve\s*\(", gfx):
        # skip the definition itself: after its ')' comes '{', not ';'
        close = gfx.index(")", m.end() - 1)
        rest = gfx[close + 1:]
        if -1 < rest.find("{") < (rest.find(";") if ";" in rest else 1 << 30):
            continue
        hit = [n for n, a, b in spans if a < m.start() < b]
        writers.add(hit[0] if hit else "<outside-known-functions>")
    extra = writers - KNOWN_VBO_WRITERS
    check(not extra, "new streaming-VBO writer(s) %s: audit against the end_frame flush before adding"
          % sorted(extra), problems)
    check("native_queue_impl" in writers and "gfx_citro3d_native_sun_probe" in writers,
          "the VBO writer scan found none of the known writers (scan broken?)", problems)

    for p in problems:
        print("  %s" % p)
    if problems:
        print("test_gpu_cache_flush: FAIL (%d problem(s))" % len(problems))
        return 1
    print("test_gpu_cache_flush: PASS (tex upload + streaming VBO flush before GPU reads; "
          "audited flush sites and VBO writer set intact)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
