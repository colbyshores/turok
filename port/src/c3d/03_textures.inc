/* === 03_textures.inc -- part of tgfx_c3d.c (SINGLE TRANSLATION UNIT). ===
 * Texture upload into PICA tiles (power-of-two pad with edge replication), create, content-hash
 * lookup, the retry throttle after an allocation failure, release.
 * Not a header; the include order in the host file is load-bearing. */
/* ============================ textures ============================
 *
 * 3DS-4: N64 texture -> PICA tile upload. Three properties drive this whole block, and each one
 * was measured elsewhere in this project before it was written down here:
 *
 *  ★ PICA stores textures TILED, not linear: 8x8 texel tiles, and inside a tile the 64 texels sit
 *    in MORTON order (the 16 4x4 sub-blocks in a 2x2 arrangement, each 2x2 within). The uploader
 *    must rearrange the texels; the sampler will not. The tile order is identical for every 32-bit
 *    format, which is what makes the OG-3DS 16-bit lomem tier a pure in-place repack later
 *    (CLAUDE.md §"CIA MEMORY MODE": "no re-swizzle needed").
 *  ★ A GPU_RGBA8 texel is ABGR IN MEMORY (byte order A,B,G,R), not RGBA. The source contract here
 *    (textload.c:333) is R,G,B,A, so every texel is reordered on the way in. Same conversion the
 *    Fast3D route's swizzleTexture does (port/fast3d/gfx_citro3d.cpp:920-962). The two helpers
 *    below are a deliberate COPY of that pair, not a link to it: that copy is C++ and static to a
 *    TU this path must not depend on once Fast3D is stripped for the 3DS release (P5).
 *  ★ C3D_TexInit needs POWER-OF-TWO dimensions, not merely multiples of 8: PICA's texture size
 *    register is log2, so a 16x24 upload is REJECTED (measured, iter 116 — the 8x8 self-test image
 *    uploaded and a 12x20 one silently did not, which is the whole reason the self-test exists).
 *    Turok's world textures are already POT (textload.c asserts `1 << shift`) but the HUD/2D set is
 *    not (32x42-style overlays, and the 1x1 white/shadow texels), so a size is rounded UP to the next
 *    power of two — with the edge row/column REPLICATED, not zero-filled, so a bilinear tap that
 *    reaches a pad texel filters the edge rather than bleeding to black — and the excess is absorbed
 *    by a uv scale (us/vs), never by resampling the image. Same `nextPOT` policy the Fast3D route
 *    applies before its own C3D_TexInit (port/fast3d/gfx_citro3d.cpp:964 + :1330).
 */
/* The tile layout itself lives in `port/include/tgfx_pica_tile.h` (plain C99, no platform dependency):
 * `c3d_next_pot`, `c3d_tile_order`, `c3d_rgba_to_abgr`, `c3d_tile_rgba8`, `c3d_untile_rgba8`. */

/* Upload result: 1 = GPU image ready, 0 = transient failure (allocation/OOM;
 * a later create may retry), -1 = permanent rejection (format/dimensions this
 * backend can never upload; tgfx_tex_create tombstones it). */
static int c3d_tex_upload(C3dTex *t, const uint32_t *src)
{
    static int s_bad_fmt_logged;
    int pw, ph;
    if ((int) t->fmt != (int) TGFX_TF_RGBA32) {
        /* No caller produces these yet (textload.c decodes EVERY N64 format to RGBA8 before it
         * reaches the HAL, and onscrn.c's 16-bit path pre-combines to RGBA8 too), so the decode
         * for them is deliberately not written on speculation — an unexercised decoder is a bug
         * farm. Log ONCE with the format so a future caller is not silently texture-less. */
        if (s_bad_fmt_logged++ == 0) {
            char line[128];
            snprintf(line, sizeof line, "[tgfx3ds] tex: fmt %d has no PICA decode - no GPU image",
                     (int) t->fmt);
            plat3dsBootLog(line);
        }
        return -1;
    }
    pw = (int) c3d_next_pot((uint32_t) t->w); ph = (int) c3d_next_pot((uint32_t) t->h);
    /* PICA's maximum texture dimension is 1024 (log2 size field is 1..1024). A larger source would
     * need a real downscale, which no caller feeds today (textload caps at the cart's texture sets),
     * so refuse loudly instead of uploading a truncated image that samples garbage past 1024. */
    if (pw > 1024 || ph > 1024) {
        static int s_big_logged;
        if (s_big_logged++ == 0) {
            char line[128];
            snprintf(line, sizeof line, "[tgfx3ds] tex: %dx%d exceeds PICA's 1024 max - no GPU image", t->w, t->h);
            plat3dsBootLog(line);
        }
        return -1;
    }
    /* #29: no image without a guaranteed way to retire it; a refusal is the same transient OOM as TexInit. */
    if (!c3d_tex_retire_reserve() || !c3d_texpool_admit(&t->tex, pw, ph, GPU_RGBA8, 0, (size_t) pw * ph * 4)) {
        /* OOM on the LINEAR heap. The reference for this failure mode is CLAUDE.md's texture-OOM
         * note (C3D_TexInit failing under FCRAM pressure is a real, observed 3DS state): leave the
         * handle GPU-less so the draw skips it (an N64 missing texture is a no-show, not garbage). */
        static int s_oom_logged;
        if (s_oom_logged++ == 0) plat3dsBootLog("[tgfx3ds] tex: C3D_TexInit FAILED (linear heap) - draw will skip");
        s_texpool_oom++;
        c3d_ret_shed();
        return 0;
    }
    c3d_tile_rgba8(src, (uint32_t *) t->tex.data, (uint32_t) t->w, (uint32_t) t->h,
                   (uint32_t) pw, (uint32_t) ph);
    /* ARM11 D-cache is NOT coherent with the PICA's reads: the tiling above is CPU stores into
     * linearAlloc memory, and without cleaning the lines the GPU fetches stale bytes — in practice
     * zeros, since a fresh C3D_TexInit image has never been read into the cache. Mandarine does not
     * emulate the cache, so every runtime-created RGBA32 texture (grass ramp, grass mask, heat
     * noise, the FX dot/streak) rendered in the emulator and sampled as empty on the console:
     * heat noise alpha 0 -> the warp invisible. ★ This flush is the coherency requirement, but it
     * was NOT the grass story: with it in, the device's TDGRASS arm still read 0 px — the no-water
     * instance's ramp UV (~28,571, the wy = -1e6 sentinel) is out of range, and the PICA sampler
     * returns 0 for an out-of-range float coordinate where GL/Mandarine clamp to the edge texel;
     * that fix is the vertex-program clamp in the grass block of tgfx_native.v.pica, held by
     * tools/test_grass_ramp_clamp.py. Same contract as c3d_tex_upload_hd (memcpy + C3D_TexFlush)
     * and tgfx_tex_update; C3D_TexFlush cleans the whole mip chain of a linear texture and is a
     * no-op for VRAM images, which the CPU cannot dirty (lib/citro3d/source/texture.c). */
    C3D_TexFlush(&t->tex);
    /* Sampler policy mirrors the GL arm's default (tgfx_gl.c): bilinear magnification and a
     * repeat wrap. ★ The per-draw G_TF_POINT bit (TGFX_MF_TEX_POINT) is a MATERIAL flag and the
     * sampler is a TEXTURE property, so the value stamped here is only the DEFAULT every draw
     * inherits — the per-draw half is asserted at the bind site (3DS-6 iter 181)
     * for the same reason the wrap pair is. It was measured inert at the HUD's
     * 2x magnification (iter 82); the lever exists because MINIFICATION is the regime where the two
     * filters differ by a whole high-pass octave (iter 180 hp ratio 0.611), and the vault's
     * `fast3d-cache-node-default-sampler-is-a-no-op-before-upload` is the hazard being avoided by
     * setting this AFTER C3D_TexInit (before the upload the param block does not exist). */
    C3D_TexSetFilter(&t->tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&t->tex, GPU_REPEAT, GPU_REPEAT);
    t->pw = pw; t->ph = ph;
    t->bw = pw; t->bh = ph;
    t->us = (float) t->w / (float) pw;
    t->vs = (float) t->h / (float) ph;
    t->ok = 1;
    tgfx_resid_set_bytes(TGFX_RK_TEX, c3d_tex_slot(t), TGFX_HEAP_GPU,
                         c3d_texpool_price(pw, ph, 4));
    /* FCRAM census: the LINEAR heap is where every one of these lives, and the whole reason the
     * upload is gated on a consuming seam is that a level decodes hundreds of them. One line every
     * 128 uploads is enough to answer "what does arming a native texture seam cost" without
     * turning the boot log into a per-texture diary (which is itself the SD-per-line trap). */
    {
        static int s_nup, s_nlog;
        if ((++s_nup % 128) == 0 || s_nlog++ == 0) {
            char line[160];
            snprintf(line, sizeof line, "[tgfx3ds] tex: %d uploaded, last %dx%d -> %dx%d, linFreeKB=%u",
                     s_nup, t->w, t->h, pw, ph, (unsigned) (linearSpaceFree() / 1024));
            plat3dsBootLog(line);
        }
    }
    return 1;
}

/* 3DS-4 self-test: prove the CPU half of the upload on the device, at boot, in one boot.log line.
 * What it can and cannot say is the point:
 *   - it CAN say the tile permutation is a bijection (round-trip back to linear == source),
 *   - it CAN say the pad band is the replicated edge (not zeros, not uninitialised FCRAM),
 *   - it CAN say the channel order is the documented ABGR one (a known R,G,B,A texel must appear as
 *     the u32 0xRRGGBBAA-free form 0xAABBGGRR-mapped value checked below),
 *   - it CANNOT say whether PICA agrees. Only a rasterized sample can (a frame-locked capture). */
void tgfx_c3d_tex_selftest(void)
{
    uint32_t img8[64], imgodd[12 * 20], back[64];
    C3dTex   *t;
    int i, mism = 0, padok = 1;
    TGfxTex  h8, hodd;
    for (i = 0; i < 64; i++) img8[i] = (uint32_t) (i * 2654435761u);
    /* A known texel for the channel assertion: R=1 G=2 B=3 A=4 -> ABGR in memory -> 0x04030201 on
     * a little-endian host. If the upload dropped/rotated a channel this is the line that says so. */
    img8[0] = 0x04030201u;
    for (i = 0; i < 12 * 20; i++) imgodd[i] = (uint32_t) (0x80000000u + (unsigned) i);
    h8   = tgfx_tex_create(8, 8, TGFX_TF_RGBA32, img8, 0x7433530000000001ULL);
    hodd = tgfx_tex_create(12, 20, TGFX_TF_RGBA32, imgodd, 0x7433530000000002ULL);
    t = (h8 > 0 && (int) h8 <= s_ntex) ? &s_textures[(int) h8 - 1] : NULL;
    if (!t || !t->ok) {
        plat3dsBootLog("[tgfx3ds] texselftest: FAILED - no 8x8 GPU image (C3D_TexInit)");
    } else {
        c3d_untile_rgba8((const uint32_t *) t->tex.data, back, 8, 8);
        for (i = 0; i < 64; i++) {
            /* `back` is ABGR as stored, so undo that one conversion before comparing to the source. */
            if (c3d_rgba_to_abgr(back[i]) != img8[i]) mism++;
        }
        if (c3d_rgba_to_abgr(back[0]) != 0x04030201u) mism += 1000;  /* channel order, reported apart */
        {
            char line[176];
            snprintf(line, sizeof line,
                     "[tgfx3ds] texselftest: 8x8 tile roundtrip mism=%d ch0=%08x (expect 04030201)",
                     mism, (unsigned) c3d_rgba_to_abgr(back[0]));
            plat3dsBootLog(line);
        }
    }
    t = (hodd > 0 && (int) hodd <= s_ntex) ? &s_textures[(int) hodd - 1] : NULL;
    if (!t || !t->ok) {
        plat3dsBootLog("[tgfx3ds] texselftest: FAILED - no 12x20 GPU image");
    } else {
        /* Padded 12x20 -> 16x32 (POT). The pad band must be a COPY of the last real column/row. */
        {
            int pw = t->pw, ph = t->ph, lw = t->w, lh = t->h;
            uint32_t *lin = (uint32_t *) malloc((size_t) pw * (size_t) ph * sizeof(uint32_t));
            if (lin) {
                c3d_untile_rgba8((const uint32_t *) t->tex.data, lin, (uint32_t) pw, (uint32_t) ph);
                /* Pad columns lw..pw-1 must equal column lw-1 of the SAME clamped source row, and
                 * pad rows lh..ph-1 must equal row lh-1 of the same clamped column — i.e. exactly the
                 * edge replication c3d_tile_rgba8 performs. Compared in SOURCE orientation (undo the
                 * ABGR conversion first) so a channel-order bug cannot hide inside a pad check. */
                for (i = 0; i < ph && padok == 1; i++) {
                    int ry = i < lh ? i : lh - 1;
                    uint32_t ref = c3d_rgba_to_abgr(lin[(uint32_t) ry * pw + (lw - 1)]);
                    for (int k = lw; k < pw; k++)
                        if (c3d_rgba_to_abgr(lin[(uint32_t) i * pw + k]) != ref) { padok = 0; break; }
                }
                for (i = 0; i < pw && padok == 1; i++)
                    for (int k = lh; k < ph; k++)
                        if (c3d_rgba_to_abgr(lin[(uint32_t) k * pw + i])
                            != c3d_rgba_to_abgr(lin[(uint32_t) (lh - 1) * pw + i])) { padok = 0; break; }
                free(lin);
            } else padok = -1;
        }
        {
            char line[176];
            snprintf(line, sizeof line,
                     "[tgfx3ds] texselftest: 12x20 -> %dx%d pad-replicate %s", t->pw, t->ph,
                     padok == 1 ? "ok" : (padok == 0 ? "BROKEN" : "skipped(malloc)"));
            plat3dsBootLog(line);
        }
    }
    if (h8)   tgfx_tex_release(h8);
    if (hodd) tgfx_tex_release(hodd);
}

/* Recent transient upload failures, throttled by render frame. A texture that
 * just failed TexInit under heap pressure should not be re-uploaded on every
 * texture-change event during the same pressure window; 60 frames (~2 s at
 * the 30 Hz tick) is long enough for the owner flush/load to change the heap
 * state, short enough that recovery is prompt. Permanent rejections do not
 * use this table - they tombstone their slot (perm_fail below). */
static struct { uint64_t hash; int frame; } s_tex_retry[16];
static unsigned s_tex_retry_i;

/* Nonzero while `hash` failed a transient upload within the last 60 render frames. */
int tgfx_tex_retry_throttled(uint64_t hash) {
    int rf = turokGfxRenderFrame(), ri;
    if (rf < 0 || hash == 0) return 0;
    for (ri = 0; ri < 16; ri++)
        if (s_tex_retry[ri].hash == hash && rf - s_tex_retry[ri].frame < 60) return 1;
    return 0;
}
static void c3d_tex_retry_note(uint64_t hash) {
    int rf = turokGfxRenderFrame();
    if (rf >= 0 && hash != 0) {
        s_tex_retry[s_tex_retry_i % 16].hash = hash;
        s_tex_retry[s_tex_retry_i % 16].frame = rf;
        s_tex_retry_i++;
    }
}

TGfxTex tgfx_tex_create(int w, int h, TGfxTexFmt fmt, const void *texels, uint64_t content_hash) {
    const int evictable = g_tgfx_tex_evictable;
    g_tgfx_tex_evictable = 0;
    if (!s_inited) tgfx_init();
    TGfxTex h2 = tgfx_tex_lookup(content_hash);
    if (h2 != TGFX_NULL) {
        C3dTex *et = &s_textures[(int) h2 - 1];
        if (!evictable)   /* a caller that keeps the handle pins the image */
            tgfx_resid_set_class(TGFX_RK_TEX, (int) h2 - 1, TGFX_RC_PINNED);
#ifdef C3D_TEXPOOL_PROOF
        c3d_texpool_stress_touch(et);
#endif
        tgfx_resid_use(TGFX_RK_TEX, (int) h2 - 1, C3D_TEXPOOL_NEXT);
        if (et->perm_fail) return TGFX_NULL;   /* permanent rejection: never re-attempt */
        if (!et->ok && texels && w > 0 && h > 0) {
            /* Hydrate a slot left GPU-less (a transient upload failure). Upload
             * into the EXISTING slot: handles already naming it stay valid,
             * unlike a rollback/recreate cycle. */
            int up;
            if (tgfx_tex_retry_throttled(content_hash)) return TGFX_NULL;   /* failed within the last 60 frames */
            up = c3d_tex_upload(et, (const uint32_t *) texels);
            if (up < 0) { et->perm_fail = 1; return TGFX_NULL; }
            if (up == 0) { c3d_tex_retry_note(content_hash); return TGFX_NULL; }   /* transient: retried after the window */
        }
        if (tgfx_owner_adopt(TGFX_RES_TEX, (uint32_t) h2))
            s_textures[(int)h2 - 1].refs++;
        return h2;
    }
    if (!texels) return TGFX_NULL;   /* NULL texels = "name an existing hash only": a miss creates nothing (turok_gfx.h, as GL) */
    if (tgfx_tex_retry_throttled(content_hash)) return TGFX_NULL;   /* transient failure inside the throttle window */
    {
        int id = -1;
        for (int i = 0; i < s_ntex; i++) if (!s_textures[i].used) { id = i; break; }
        if (id < 0) {
            if (s_ntex == s_captex) {
                int nc = s_captex ? s_captex * 2 : 128;
                C3dTex *nt;
                if (!tgfx_resid_reserve(TGFX_RK_TEX, nc)) { s_reg_fail++; return TGFX_NULL; }
                nt = (C3dTex *)realloc(s_textures, nc * sizeof(C3dTex));
                if (!nt) { s_reg_fail++; return TGFX_NULL; }
                s_textures = nt; s_captex = nc;
            }
            id = s_ntex++;
        }
        {
            C3dTex *t = &s_textures[id];
            memset(t, 0, sizeof *t);
            t->w = w; t->h = h; t->fmt = (int)fmt;
            t->hash = content_hash; t->used = 1; t->refs = 1;
            tgfx_resid_track(TGFX_RK_TEX, id, evictable ? TGFX_RC_EVICTABLE : TGFX_RC_PINNED);
            tgfx_resid_use(TGFX_RK_TEX, id, C3D_TEXPOOL_NEXT);
            /* 3DS-4: decode -> tile -> C3D_TexInit (see c3d_tex_upload above). */
            if (texels && w > 0 && h > 0) {
                int up = c3d_tex_upload(t, (const uint32_t *) texels);
                if (up < 0) {
                    /* Permanent rejection (format/dimensions): tombstone the slot.
                     * The handle stays published so materials name it, tgfx_tex_alive
                     * stays false, the apply path skips its draws explicitly, and the
                     * lookup above returns TGFX_NULL without ever re-attempting. */
                    t->perm_fail = 1;
                } else if (up == 0) {
                    /* Transient failure (TexInit under heap pressure): roll the slot
                     * back as before, and throttle re-upload of this content for 60
                     * render frames so a sustained-OOM window does not pay a TexInit
                     * attempt on every texture-change event. */
                    static int s_oomlog; static unsigned s_tex_oom;
                    s_tex_oom++;
                    c3d_tex_retry_note(content_hash);
                    if (s_oomlog++ < 4) {
                        char lb[128];
                        snprintf(lb, sizeof lb, "[tgfx3ds] tex create rolled back (no GPU image, oom #%u)", s_tex_oom);
                        plat3dsBootLog(lb);
                    }
                    tgfx_resid_untrack(TGFX_RK_TEX, id);
                    memset(t, 0, sizeof *t);
                    return TGFX_NULL;
                }
            }
        }
        if (!tgfx_hidx_insert(&s_texidx, id, content_hash)) s_texidx_bad = 1;   /* TEXLOOKUP-O1 */
        tgfx_owner_adopt(TGFX_RES_TEX, (uint32_t)(id + 1));
        return (TGfxTex)(id + 1);
    }
}
/* Pack image (common/08_hdtex.inc): the chain is already PICA-tiled in its GPU format, so the upload is a copy plus a
 * cache flush. Same pool, residency class and retire rules as an RGBA8 image; priced at its real bytes. */
static int c3d_tex_upload_hd(C3dTex *t, const TGfxHdImage *im) {
    /* the pack index byte -> PICA format (tools/hd/build_n64_pack.py FMT); anything else is refused (perm) */
    static const GPU_TEXCOLOR k_fmt[7] = { GPU_ETC1, GPU_ETC1A4, GPU_RGBA5551, GPU_LA8, GPU_LA4, GPU_L8, GPU_RGBA8 };
    GPU_TEXCOLOR fmt;
    if (im->fmt < 0 || im->fmt > 6) return -1;
    fmt = k_fmt[im->fmt];
    if (!c3d_tex_retire_reserve() || !c3d_texpool_admit(&t->tex, im->w, im->h, fmt, im->levels - 1, im->bytes)) {
        s_texpool_oom++;
        c3d_ret_shed();
        return 0;
    }
    if (C3D_TexCalcTotalSize(t->tex.size, im->levels - 1) != im->bytes) {   /* the pack disagrees with PICA */
        C3D_TexDelete(&t->tex);
        return -1;
    }
    memcpy(t->tex.data, im->data, im->bytes);
    C3D_TexFlush(&t->tex);
    /* Forsaken's sampler for its Gaussian-mipped packs: bilinear within a level, nearest level
     * (forsaken docs/notes/MIPMAP_EVIDENCE.md). The per-draw bind re-asserts mag/min only (09_*.inc). */
    C3D_TexSetFilter(&t->tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetFilterMipmap(&t->tex, GPU_NEAREST);
    C3D_TexSetWrap(&t->tex, GPU_REPEAT, GPU_REPEAT);
    t->pw = im->w; t->ph = im->h;
    t->bw = im->bias_w; t->bh = im->bias_h;
    t->us = 1.0f; t->vs = 1.0f;
    t->ok = 1;
    tgfx_resid_set_bytes(TGFX_RK_TEX, c3d_tex_slot(t), TGFX_HEAP_GPU, im->bytes);
    return 1;
}

TGfxTex tgfx_tex_create_hd(const TGfxHdImage *im, uint64_t content_hash) {
    const int evictable = g_tgfx_tex_evictable;
    TGfxTex h2;
    g_tgfx_tex_evictable = 0;
    if (!s_inited) tgfx_init();
    h2 = tgfx_tex_lookup(content_hash);
    if (h2 != TGFX_NULL) {
        /* An evicted HD image: re-upload into its slot, like the hydrate branch of tgfx_tex_create. */
        C3dTex *et = &s_textures[(int) h2 - 1];
        if (et->perm_fail) return TGFX_NULL;
        if (!evictable) tgfx_resid_set_class(TGFX_RK_TEX, (int) h2 - 1, TGFX_RC_PINNED);
        tgfx_resid_use(TGFX_RK_TEX, (int) h2 - 1, C3D_TEXPOOL_NEXT);
        if (!et->ok && im && im->data) {
            int up = c3d_tex_upload_hd(et, im);
            if (up < 0) { et->perm_fail = 1; return TGFX_NULL; }
            if (up == 0) return TGFX_NULL;
        }
        if (tgfx_owner_adopt(TGFX_RES_TEX, (uint32_t) h2)) et->refs++;
        return h2;
    }
    if (!im || !im->data || im->levels < 1) return TGFX_NULL;   /* NULL = name an existing hash only */
    {
        int id = -1, up;
        C3dTex *t;
        for (int i = 0; i < s_ntex; i++) if (!s_textures[i].used) { id = i; break; }
        if (id < 0) {
            if (s_ntex == s_captex) {
                int nc = s_captex ? s_captex * 2 : 128;
                C3dTex *nt;
                if (!tgfx_resid_reserve(TGFX_RK_TEX, nc)) { s_reg_fail++; return TGFX_NULL; }
                nt = (C3dTex *) realloc(s_textures, nc * sizeof(C3dTex));
                if (!nt) { s_reg_fail++; return TGFX_NULL; }
                s_textures = nt; s_captex = nc;
            }
            id = s_ntex++;
        }
        t = &s_textures[id];
        memset(t, 0, sizeof *t);
        t->w = im->w; t->h = im->h; t->fmt = -1;   /* not an RGBA8 slot: the RGBA hydrate path rejects it */
        t->hash = content_hash; t->used = 1; t->refs = 1;
        tgfx_resid_track(TGFX_RK_TEX, id, evictable ? TGFX_RC_EVICTABLE : TGFX_RC_PINNED);
        tgfx_resid_use(TGFX_RK_TEX, id, C3D_TEXPOOL_NEXT);
        up = c3d_tex_upload_hd(t, im);
        if (up <= 0) {                     /* no slot without an image: the caller draws the N64 texture */
            tgfx_resid_untrack(TGFX_RK_TEX, id);
            memset(t, 0, sizeof *t);
            return TGFX_NULL;
        }
        if (!tgfx_hidx_insert(&s_texidx, id, content_hash)) s_texidx_bad = 1;
        tgfx_owner_adopt(TGFX_RES_TEX, (uint32_t) (id + 1));
        return (TGfxTex) (id + 1);
    }
}

/* 3DS-4: the GPU texture behind a HAL handle, for the RECORD/REPLAY queue. Returned as `void *`
 * because this file is C and gfx_citro3d.cpp is C++ (the extern is `const void *` there); the
 * object is a C3D_Tex and only that TU dereferences it. Returns 0 when the handle has no GPU image
 * yet, so the caller can queue an UNTEXTURED cmd instead of binding a texture that does not exist.
 * `us`/`vs` are the padded-dimension uv scale the vertex stage must apply. */
int tgfx_c3d_tex_gpu(TGfxTex h, const void **tex, float *us, float *vs)
{
    int i = (int) h - 1;
    if (tex) *tex = NULL;
    if (i < 0 || i >= s_ntex || !s_textures[i].used || !s_textures[i].ok) return 0;
    if (tex) *tex = &s_textures[i].tex;
    if (us) *us = s_textures[i].us;
    if (vs) *vs = s_textures[i].vs;
    return 1;
}
/* Linear scan; used only after a failed index insert latched s_texidx_bad. */
static TGfxTex tex_lookup_scan_fallback(uint64_t content_hash) {
    for (int i = 0; i < s_ntex; i++)
        if (s_textures[i].used && s_textures[i].hash == content_hash) return (TGfxTex)(i + 1);
    return TGFX_NULL;
}
TGfxTex tgfx_tex_lookup(uint64_t content_hash) {
    static unsigned s_steps;
    TGfxTex r = TGFX_NULL;
    int i;
    if (content_hash == 0) return TGFX_NULL;
    if (s_texidx_bad) {
        r = tex_lookup_scan_fallback(content_hash);
    } else {
        i = tgfx_hidx_find(&s_texidx, content_hash, &s_steps);
        if (i >= 0 && i < s_ntex && s_textures[i].used && s_textures[i].hash == content_hash)
            r = (TGfxTex)(i + 1);
    }
    return r;
}
/* A true answer is a use: the texture loader asks this, then draws with the handle without a create. */
int tgfx_tex_update(TGfxTex h, const void *texels) {
    const int i = (int) h - 1;
    C3dTex *t;
    if (i < 0 || i >= s_ntex || !texels) return 0;
    t = &s_textures[i];
    if (!t->used || !t->ok || t->perm_fail || t->fmt != (int) TGFX_TF_RGBA32) return 0;
    if (t->w == t->pw && t->h == t->ph)
        c3d_tile_rgba8_exact((const uint32_t *) texels, (uint32_t *) t->tex.data, (uint32_t) t->w, (uint32_t) t->h);
    else
        c3d_tile_rgba8((const uint32_t *) texels, (uint32_t *) t->tex.data, (uint32_t) t->w, (uint32_t) t->h,
                       (uint32_t) t->pw, (uint32_t) t->ph);
    C3D_TexFlush(&t->tex);
    return 1;
}

int tgfx_tex_alive(TGfxTex h) {
    int i = (int) h - 1;
    if (i < 0 || i >= s_ntex || !s_textures[i].used) return 0;
#ifdef C3D_TEXPOOL_PROOF
    c3d_texpool_stress_touch(&s_textures[i]);
#endif
    if (!s_textures[i].ok) return 0;
    tgfx_resid_use(TGFX_RK_TEX, i, C3D_TEXPOOL_NEXT);
    return 1;
}
uint64_t tgfx_tex_hash(TGfxTex t) {
    int i = (int) t - 1;
    return (i >= 0 && i < s_ntex && s_textures[i].used) ? s_textures[i].hash : 0;
}
uint64_t tgfx_mesh_hash(TGfxMesh m) {
    int i = (int) m - 1;
    return (i >= 0 && i < s_nmesh && s_meshes[i].used) ? s_meshes[i].hash : 0;
}
/* Drop a texture's image now (the HD option switch, an HD image replacing an N64 one): the eviction the pool
 * makes under pressure, so an image a queued draw still names waits on the retire list. */
void tgfx_tex_evict(TGfxTex t) {
    int i = (int) t - 1;
    if (i < 0 || i >= s_ntex || !s_textures[i].used || !s_textures[i].ok) return;
    c3d_texpool_evict_one(&s_textures[i]);
}
void tgfx_tex_release(TGfxTex t) {
    int i = (int)t - 1;
    if (i < 0 || i >= s_ntex || !s_textures[i].used) return;
    /* PD-revision 4: refcounted (content-hash dedup shares one object between blocks). */
    if (--s_textures[i].refs > 0) return;
    /* 3DS-4: citro3d owns the tiled allocation — C3D_TexDelete is the ONLY release path. */
    if (s_textures[i].ok) { c3d_tex_free_image(&s_textures[i]); s_textures[i].ok = 0; }
    tgfx_resid_untrack(TGFX_RK_TEX, i);
    tgfx_hidx_remove(&s_texidx, i);   /* TEXLOOKUP-O1: unlink before the slot stops being used */
    s_textures[i].used = 0; s_textures[i].hash = 0; s_textures[i].refs = 0;
}
