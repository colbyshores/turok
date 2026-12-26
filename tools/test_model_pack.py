#!/usr/bin/env python3
"""test_model_pack.py -- the enemy model pack's loader (port/src/turok_models.c) on good, damaged and hostile packs.

Builds a tiny valid pack here (no game data), then damages it one way at a time. A good pack serves its look; every other one
leaves turokModelFind or turokModelGet without a look, which is the original model, and never crashes. Compiled -m32 with the
address-independent parts of the real header, so a layout change in turok_models.h that the packer does not follow fails too."""
import os, struct, subprocess, sys, tempfile, zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CART = 0x1234ABCD
DRIVER = r'''
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "turok_models.h"
void turokLogf(const char *fmt, ...) { (void) fmt; }
int g_cfg_new_models = 1;
static unsigned s_frame = 1;
static const char *s_path;
unsigned tgfx_native_frame_no(void) { return s_frame; }
unsigned turokHdCartId(void) { return 0x1234ABCDu; }
int turokFindDataFile(const char *n, char *p, size_t k) { (void) n; if (!s_path) return 0; snprintf(p, k, "%s", s_path); return 1; }
static int s_tex;
static unsigned char s_img[32];
TGfxTex tgfx_tex_create_hd(const TGfxHdImage *im, uint64_t h) { (void) h; s_tex = im->w * 1000 + im->h + ((const uint8_t *) im->data)[0]; memcpy(s_img, im->data, 32); return 7; }
int main(int argc, char **argv)
{
    uint8_t part[64];
    const TModel *m = NULL;
    int look, i;
    memset(part, 0, sizeof part);
    part[1] = 3;
    s_path = argc > 1 ? argv[1] : NULL;
    turokModelsInit();
    if (!turokModelsInstalled() || !turokModelsEnabled()) { puts("not installed"); return 0; }
    part[1] = 4;
    if (turokModelFind(9, part, 2) != -1 || turokModelFind(8, part, 2) != -1) { puts("WRONG MATCH"); return 1; }
    part[1] = 3;
    look = turokModelFind(9, part, 2);
    if (look < 0) { puts("no look"); return 0; }
    for (i = 0; i < 400 && !(m = turokModelGet(look)); i++) { usleep(1000); s_frame++; }
    if (!m) { puts("unreadable"); return 0; }
    turokModelTexture(look, 0);
    if (turokModelBody(m, 1, 7) != 5 || turokModelBody(m, 1, 6) != 0 || turokModelBody(m, 0, 7) != 1) { puts("WRONG SECTIONS"); return 1; }
    i = s_tex;
    turokModelDamaged(look, 1u << 2);        /* blocks 1 and 3 are region 2: damaged (9), the others clean (5) */
    if (s_img[0] != 5 || s_img[8] != 9 || s_img[16] != 5 || s_img[31] != 9) { puts("WRONG BLOCKS"); return 1; }
    turokModelDamaged(look, 1u << 3);
    if (s_img[8] != 5) { puts("WRONG BLOCKS"); return 1; }
    s_tex = i;
    printf("look nodes=%d bones=%d unit=%g tris=%u tex=%d\n", m->nnodes, m->nbones, m->unit, m->mesh[1][0].ni / 3, s_tex);
    return 0;
}
'''
NODES, GROUPS = 64, 6


def blob(bone_code=0, index=2, size_lie=0, palette=1, nskins=2, nalts=1, damage=1):
    head = 12 + NODES + 2 * NODES + 8 + NODES + 4 + 16 + 16 + 2 * GROUPS * 20 + NODES * 72 + 2 * GROUPS * 16 + 16 + NODES
    head += -head % 4
    v = b''.join(struct.pack('<3hH2h4B', x, 0, 0, bone_code, 0, 0, 0, 0, 127, 255) for x in (0, 1, 2))
    i = struct.pack('<3H', 0, 1, index) + b'\0\0'
    vtx, idx = head, head + len(v)
    tex = idx + len(i)
    skins = tex + 32
    pad = lambda x, k: bytes(x) + bytes(k - len(x))
    out = struct.pack('<H4BHf', 9, 2, 1, 2, 1, nskins, 32.0)
    out += pad([255, 3], NODES) + struct.pack(f'<{NODES}H', 1, *[0] * 63) + pad([0], 4) + pad([0], 4) + pad([0], NODES) + pad([1, 1], 4)
    out += bytes(16) + pad([palette], 8) * 2 + bytes(2 * GROUPS * 20)
    out += struct.pack('<12f', 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0) + bytes(63 * 48) + bytes(NODES * 24)
    mesh = struct.pack('<4I', 3, vtx, 3, idx) + bytes(16 * (GROUPS - 1))
    alts = skins + 2 * (16 + NODES)
    blocks = alts + 4 if damage else 0
    out += mesh * 2 + struct.pack('<2I', skins, blocks) + bytes([0, 2]) + bytes(NODES - 2) + struct.pack('<2I', nalts, alts)
    out += bytes(head - len(out)) + v + i + bytes([5] * 32)
    skin = struct.pack('<BBHHHII', 0, 1, 8, 8, 0, tex, 32 + size_lie) + bytes([255] * NODES)
    other = struct.pack('<BBHHHII', 0, 1, 8, 8, 0, alts + 8, 32 + size_lie) + bytes([255] * NODES)
    return out + skin + other + struct.pack('<BBH', 1, 7, 5) + bytes([0, 2, 0, 2]) + bytes([9] * 32)


def pack(b, version=4, cart=CART, crc=None, size=None, index_crc=None):
    index = struct.pack('<HHIII', 9, 0, 32 + 80, len(b), zlib.crc32(b) if crc is None else crc) + bytes([255, 3]) + bytes([255] * 62)
    total = 32 + 80 + len(b) if size is None else size
    return struct.pack('<8sIIIIII', b'TRKMDLP1', version, cart, 1, total, zlib.crc32(index) if index_crc is None else index_crc, 0) + index + b


def main():
    good = pack(blob())
    cases = [
        ('a good pack', good, 'look nodes=2 bones=1 unit=32 tris=1 tex=8013'),
        ('no pack', None, 'not installed'),
        ('an empty file', b'', 'not installed'),
        ('a cut header', good[:20], 'not installed'),
        ('a cut file', good[:-10], 'not installed'),
        ('another version', pack(blob(), version=1), 'not installed'),
        ('another cart', pack(blob(), cart=1), 'not installed'),
        ('a damaged index', pack(blob(), index_crc=1), 'not installed'),
        ('a damaged look', good[:-3] + b'abc', 'unreadable'),
        ('a vertex on a bone the draw has not', pack(blob(bone_code=5)), 'unreadable'),
        ('its second bone', pack(blob(bone_code=5 << 5)), 'unreadable'),
        ('an index past the vertices', pack(blob(index=3)), 'unreadable'),
        ('a texture past the end', pack(blob(size_lie=4096)), 'unreadable'),
        ('more bones than a draw holds', pack(blob(palette=20)), 'unreadable'),
        ('a draw without bones', pack(blob(palette=0)), 'unreadable'),
        ('more parts than there are', pack(blob(nalts=400)), 'unreadable'),
        ('more skins than there are', pack(blob(nskins=40)), 'unreadable'),
    ]
    bad = 0
    with tempfile.TemporaryDirectory() as d:
        open(f'{d}/t.c', 'w').write(DRIVER)
        cc = ['gcc', '-m32', '-O1', '-g', '-Wall', '-Wno-unused-function', '-DPLATFORM_PORT=1', f'-I{ROOT}/port/include', f'{d}/t.c',
              f'{ROOT}/port/src/turok_models.c', f'{ROOT}/port/src/crc32.c', '-lpthread', '-o', f'{d}/t']
        r = subprocess.run(cc, capture_output=True, text=True)
        if r.returncode:
            sys.exit('test_model_pack: FAIL: does not compile\n' + r.stderr)
        for name, data, want in cases:
            args = [f'{d}/t']
            if data is not None:
                open(f'{d}/p.pak', 'wb').write(data)
                args.append(f'{d}/p.pak')
            r = subprocess.run(args, capture_output=True, text=True, timeout=30)
            if r.returncode or r.stdout.strip() != want:
                bad += 1
                print(f'  {name}: got "{r.stdout.strip()}" (exit {r.returncode}), want "{want}"')
    print(f'test_model_pack: {"FAIL" if bad else "PASS"} ({len(cases) - bad} of {len(cases)} cases)')
    sys.exit(1 if bad else 0)


main()
