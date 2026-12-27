// gfx_cmddump.inc -- the command-list dump of gfx_citro3d.cpp, in a build made with Makefile.3ds CMDDUMP=1 only
// (tools/pica_cmd_diff.py compares two of them: the proof that a renderer change queues the same words).
// When `gpuprobe 1` and `capture_frame N` are set in turok.dev.cfg, the left-eye
// list (the words between its two C3D_FrameSplit calls) of render frame N is written raw to
// sdmc:/3ds/turok/cmdlist_<N>.log (.log: the appliance HTTP server refuses other extensions). Mono is
// dumped too: the eye list is forced open for that one frame. tools/pica_cmd_diff.py reads the file.
static bool cmdDumpWanted(void) {
    return g_cfg_gpuprobe && g_cfg_capture_frame >= 0 && turokGfxRenderFrame() == g_cfg_capture_frame;
}
static void cmdDumpWrite(const u32 *words, u32 n) {
    char path[96];
    snprintf(path, sizeof path, "sdmc:/3ds/turok/cmdlist_%d.log", g_cfg_capture_frame);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fwrite(words, 4, n, f);
    fclose(f);
}
// The list names its vertices and textures by address, so equal words do not prove equal draws. This walks
// the dumped list and writes, per GPUREG_DRAWARRAYS, six words to sdmc:/3ds/turok/cmddata_<N>.log:
// draw ordinal, first vertex, vertex count, and FNV-1a hashes of the vertex values and of the image (all its levels)
// of each enabled texture unit (0 = unit off). tools/pica_cmd_diff.py `data` compares two such files.
extern "C" u32 osConvertVirtToPhys(const void *vaddr);   // libctru
static u32 cmdDumpHashMore(u32 h, const u8 *p, u32 n) {
    while (n--) { h ^= *p++; h *= 16777619u; }
    return h;
}
static u32 cmdDumpHash(const u8 *p, u32 n) { return cmdDumpHashMore(2166136261u, p, n); }
// The vertex hash covers what the vertex shader receives, not the stored bytes, so builds that store a
// stream in different formats hash equal exactly when the streams are equal: per vertex the ten floats
// v0.xyzw, v1.xy, v2.xyzw. The fetch follows the PICA loader from the dumped registers: buffer 0's
// components in permutation order, each aligned to its element size, integer components converted to
// float, and a component the format does not supply left at its default (0, or 1 for w).
static u32 cmdDumpVtxHash(const u32 *reg, u32 first, u32 cnt) {
    static const u8 esz[4] = { 1, 1, 2, 4 };   // GPU_BYTE, GPU_UNSIGNED_BYTE, GPU_SHORT, GPU_FLOAT
    const u64 fmt = reg[GPUREG_ATTRIBBUFFERS_FORMAT_LOW] | ((u64)(reg[GPUREG_ATTRIBBUFFERS_FORMAT_HIGH] & 0xFFFF) << 32);
    const u32 cfg2 = reg[GPUREG_ATTRIBBUFFER0_CONFIG2];
    const u64 perm = reg[GPUREG_ATTRIBBUFFER0_CONFIG1] | ((u64)(cfg2 & 0xFFFF) << 32);
    const u32 stride = (cfg2 >> 16) & 0xFF, ncomp = cfg2 >> 28;
    const u32 off = (reg[GPUREG_ATTRIBBUFFERS_LOC] << 3) + reg[GPUREG_ATTRIBBUFFER0_OFFSET]
                  - osConvertVirtToPhys((const void *)sLinBase);
    if (!sLinBase || off >= 0x08000000u) return 0;
    const u8 *base = (const u8 *)(sLinBase + off);
    u32 h = 2166136261u;
    for (u32 i = 0; i < cnt; i++) {
        const u8 *p = base + (size_t)(first + i) * stride;
        float a[3][4] = { { 0.f, 0.f, 0.f, 1.f }, { 0.f, 0.f, 0.f, 1.f }, { 0.f, 0.f, 0.f, 1.f } };
        u32 o = 0;
        for (u32 c = 0; c < ncomp; c++) {
            const u32 id = (u32)(perm >> (4 * c)) & 0xF;
            if (id >= 12) { o = ((o + 3) & ~3u) + (id - 11) * 4; continue; }   // a padding component
            const u32 f = (u32)(fmt >> (4 * id)) & 0xF, type = f & 3, n = (f >> 2) + 1, sz = esz[type];
            o = (o + sz - 1) & ~(sz - 1);
            for (u32 j = 0; j < n; j++, o += sz) {
                float v; s16 w;
                switch (type) {
                    case 0:  v = (float)(s8)p[o]; break;
                    case 1:  v = (float)p[o]; break;
                    case 2:  memcpy(&w, p + o, 2); v = (float)w; break;
                    default: memcpy(&v, p + o, 4); break;
                }
                if (id < 3) a[id][j] = v;
            }
        }
        const float ten[10] = { a[0][0], a[0][1], a[0][2], a[0][3], a[1][0], a[1][1],
                                a[2][0], a[2][1], a[2][2], a[2][3] };
        h = cmdDumpHashMore(h, (const u8 *)ten, sizeof ten);
    }
    return h;
}
static u32 cmdDumpTexHash(u32 addr, u32 dim, u32 type, u32 lod) {
    static const u8 bits[14] = { 32, 24, 16, 16, 16, 16, 16, 8, 8, 8, 4, 4, 4, 8 };
    static u32 sAddr[2], sDim[2], sType[2], sLod[2], sHash[2], sNext;
    u32 w = dim >> 16, h = dim & 0xFFFF;
    if (!addr || !w || !h || type > 13) return 0;
    for (int i = 0; i < 2; i++)
        if (sAddr[i] == addr && sDim[i] == dim && sType[i] == type && sLod[i] == lod) return sHash[i];
    const u32 off = (addr << 3) - osConvertVirtToPhys((const void *)sLinBase);   // linear-heap images only
    if (off >= 0x08000000u) return 0;
    u32 bytes = 0;
    for (u32 l = 0; l <= ((lod >> 16) & 0xF); l++) bytes += ((w >> l) * (h >> l) * bits[type]) >> 3;
    u32 hv = cmdDumpHash((const u8 *)(sLinBase + off), bytes);
    sAddr[sNext] = addr; sDim[sNext] = dim; sType[sNext] = type; sLod[sNext] = lod; sHash[sNext] = hv;
    sNext ^= 1;
    return hv;
}
static void cmdDumpWriteData(const u32 *w, u32 n) {
    char path[96];
    snprintf(path, sizeof path, "sdmc:/3ds/turok/cmddata_%d.log", g_cfg_capture_frame);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    u32 reg[0x300];
    memset(reg, 0, sizeof reg);
    // The vertex buffer's location and component order are sent once per frame, in front of the list.
    // The attribute types and the stride are not seeded: the list has to set them before its first
    // draw, because the right eye resubmits it over whatever format the left eye ended in.
    reg[GPUREG_ATTRIBBUFFERS_LOC] = sBufInfo->base_paddr >> 3;
    reg[GPUREG_ATTRIBBUFFER0_OFFSET] = sBufInfo->buffers[0].offset;
    reg[GPUREG_ATTRIBBUFFER0_CONFIG1] = sBufInfo->buffers[0].flags[0];
    u32 draw = 0;
    for (u32 i = 0; i + 1 < n; ) {
        const u32 hdr = w[i + 1], id = hdr & 0x3FF, extra = (hdr >> 20) & 0xFF, inc = hdr >> 31;
        for (u32 k = 0; k <= extra && i + 1 + k < n; k++) {
            const u32 r = (inc ? id + k : id), v = (k == 0) ? w[i] : w[i + 1 + k];
            if (r >= 0x300) continue;
            u32 bytesMask = 0;      // only the bytes the command names are written
            for (u32 m = 0; m < 4; m++) if (hdr & (1u << (16 + m))) bytesMask |= 0xFFu << (8 * m);
            reg[r] = (reg[r] & ~bytesMask) | (v & bytesMask);
            if (r == GPUREG_DRAWARRAYS && v) {
                const u32 first = reg[GPUREG_VERTEX_OFFSET], cnt = reg[GPUREG_NUMVERTICES];
                u32 rec[6] = { draw++, first, cnt, 0, 0, 0 };
                rec[3] = cmdDumpVtxHash(reg, first, cnt);
                if (reg[GPUREG_TEXUNIT_CONFIG] & 1)
                    rec[4] = cmdDumpTexHash(reg[GPUREG_TEXUNIT0_ADDR1], reg[GPUREG_TEXUNIT0_DIM], reg[GPUREG_TEXUNIT0_TYPE],
                                            reg[GPUREG_TEXUNIT0_LOD]);
                if (reg[GPUREG_TEXUNIT_CONFIG] & 2)
                    rec[5] = cmdDumpTexHash(reg[GPUREG_TEXUNIT1_ADDR], reg[GPUREG_TEXUNIT1_DIM], reg[GPUREG_TEXUNIT1_TYPE],
                                            reg[GPUREG_TEXUNIT1_LOD]);
                fwrite(rec, 4, 6, f);
            }
        }
        i += 2 + extra;
        i += i & 1;
    }
    fclose(f);
}
