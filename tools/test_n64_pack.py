#!/usr/bin/env python3
"""test_n64_pack.py -- gate for the baked N64 texture pack (tools/hd/build_n64_pack.py) and the two-pack loader
(port/src/common/08_hdtex.inc), on synthetic fixtures (no ROM, no iDDQD archive).

1. Formats: pica_native.py's encoder against port/include/tgfx_pica_tile.h's c3d_decode_native (compiled here),
   every native format, round trip exact on representable texels.
2. Gate: etc1_gate.py's thresholds are the owner's (dE76 p99 10, max 20, worst block 6.67, edge 6.67); a smooth
   opaque gradient passes and a hard-edged low-colour sprite fails.
3. Builder: a fake texset dump -> ETC1 by default (colour, grey and palette-animated alike), and the lossless
   exception classes (grey partial-alpha masks LA4/LA8, tiny hard-edged, <= 4 colours hard-edged, gate failure in its
   exact format); the non-square chain stopped at its 16-texel side, level 0 exact, header/index CRCs and the cart id,
   the not-baked texture listed.
4. Loader: the REAL 08_hdtex.inc compiled against stub backends, an HD pack and a baked pack for one fake cart:
   precedence HD entry > baked entry > raw (TGFX_NULL) with the option on, baked > raw with it off; a failed HD read
   falls back to the baked image; the toggle switches sources both ways; the cart-id guard refuses each pack on
   another cart; a corrupt pack and a pack with the other pack's magic are refused at open. Both reader arms: the
   default (every read on the reader thread) and TUROK_N64PACK_SYNC=1 (a baked entry read on first use).
Needs gcc, tex3ds, numpy, Pillow. PASS/FAIL lines; exit 1 on failure.
"""
import os, struct, subprocess, sys, tempfile, zlib
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HD = os.path.join(ROOT, 'tools', 'hd')
sys.path.insert(0, HD)
import pica_native as pn  # noqa: E402
import etc1_gate  # noqa: E402

fails = []


def check(cond, what):
    print(('PASS  ' if cond else 'FAIL  ') + what)
    if not cond:
        fails.append(what)


def cc(src, exe, extra=()):
    r = subprocess.run(['gcc', '-O1', '-w', '-I' + os.path.join(ROOT, 'port', 'include'), *extra, '-o', exe, src, '-lpthread'],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[:3000])
    return r.returncode == 0


with tempfile.TemporaryDirectory() as T:
    # ---------------------------------------------------------------- 1. native formats
    rng = np.random.RandomState(7)
    S5 = np.array([(v * 255) // 31 for v in range(32)], np.uint8)
    imgs = {
        'rgba5551': np.stack([S5[rng.randint(0, 32, (16, 32))] for _ in range(3)] + [rng.choice([0, 255], (16, 32)).astype(np.uint8)], -1),
        'la8': None, 'la4': None, 'l8': None, 'rgba8': rng.randint(0, 256, (16, 32, 4)).astype(np.uint8),
    }
    L = rng.randint(0, 256, (16, 32)).astype(np.uint8)
    A = rng.randint(0, 256, (16, 32)).astype(np.uint8)
    imgs['la8'] = np.stack([L, L, L, A], -1)
    L4 = (rng.randint(0, 16, (16, 32)) * 17).astype(np.uint8)
    A4 = (rng.randint(0, 16, (16, 32)) * 17).astype(np.uint8)
    imgs['la4'] = np.stack([L4, L4, L4, A4], -1)
    imgs['l8'] = np.stack([L, L, L, np.full_like(L, 255)], -1)
    codes = {'rgba5551': 2, 'la8': 3, 'la4': 4, 'l8': 5, 'rgba8': 6}
    drv = os.path.join(T, 'dec.c')
    open(drv, 'w').write(r'''
#include <stdio.h>
#include <stdlib.h>
#include "tgfx_pica_tile.h"
int main(int argc, char **argv) { int fmt = atoi(argv[1]); uint32_t w = 32, h = 16; static uint8_t in[16 * 32 * 4]; static uint32_t out[16 * 32];
  size_t n = fread(in, 1, sizeof in, stdin); (void) n; if (!c3d_decode_native(fmt, in, out, w, h)) return 2;
  fwrite(out, 4, w * h, stdout); return 0; }''')
    ok = cc(drv, os.path.join(T, 'dec'))
    for f, img in imgs.items():
        enc = pn.encode_level(img, f)
        py = pn.decode_level(enc, 32, 16, f)
        r = subprocess.run([os.path.join(T, 'dec'), str(codes[f])], input=enc, capture_output=True) if ok else None
        c = np.frombuffer(r.stdout, np.uint8).reshape(16, 32, 4) if r and r.returncode == 0 else None
        exact = np.abs(py.astype(int) - img.astype(int)).max() <= (1 if f == 'rgba5551' else 0)
        check(exact and c is not None and (c == py).all(),
              '%s: encode/decode round trip within %d/255, C decoder == Python decoder' % (f, 1 if f == 'rgba5551' else 0))

    # ---------------------------------------------------------------- 2. the perceptual gate
    check(etc1_gate.THRESHOLDS == dict(DE_P99=10.0, DE_MAX=20.0, BLK_DE=20.0 / 3, EDGE=20.0 / 3, EDGE_GRAD=48.0, MAG=4),
          'etc1 gate thresholds are the owner\'s (dE76 p99 10, max 20, worst block 6.67, edge 6.67 at grad 48, x4 magnified)')
    from build_n64_pack import etc1_try, build_entry, chain_dims  # noqa: E402
    y, x = np.mgrid[0:32, 0:32].astype(np.float32)
    smooth = np.stack([60 + 2 * x, 80 + 1.5 * y, 120 + x * 0.5 + y * 0.5, np.full_like(x, 255)], -1).astype(np.uint8)
    _, s_smooth, _ = etc1_try(smooth, True, 'tex3ds')
    sprite = np.zeros((32, 32, 4), np.uint8)
    sprite[..., 3] = 255
    sprite[::2, :, 0] = 255
    sprite[:, ::3, 2] = 255
    sprite[8:24, 8:24, 1] = 200
    _, s_sprite, _ = etc1_try(sprite, True, 'tex3ds')
    check(etc1_gate.passes(s_smooth), 'a smooth opaque gradient passes the ETC1 gate (%s)' % {k: round(v, 2) for k, v in s_smooth.items()})
    check(not etc1_gate.passes(s_sprite), 'a hard-edged low-colour sprite fails the gate (%s)' % {k: round(v, 2) for k, v in s_sprite.items()})
    check(chain_dims(64, 64)[-1] == (8, 8) and chain_dims(64, 32)[-1] == (32, 16) and chain_dims(32, 8) == [(32, 8)],
          'chains: square to 8x8, non-square to the 16-texel short side')

    # ---------------------------------------------------------------- 3. the builder on a fake dump
    D = os.path.join(T, 'dump')
    os.makedirs(D)
    checker = np.zeros((32, 32, 4), np.uint8)
    checker[..., 3] = 255
    checker[(np.indices((32, 32)).sum(0) // 4) % 2 == 1, :3] = (250, 240, 30)
    tex = {0: imgs['l8'], 1: imgs['la4'], 2: imgs['la8'], 3: imgs['rgba5551'], 4: np.zeros((16, 4, 4), np.uint8),
           5: smooth, 6: np.repeat(np.repeat(imgs['rgba5551'][:8, :8], 2, 0), 8, 1),    # 6: 16x64 non-square
           7: smooth.copy(), 8: smooth[:16, :16].copy(), 9: checker, 10: None}
    tex[8][6:8, :, :3] = 255                         # 8: a 16x16 colour texture with a hard white stripe
    g = smooth[..., 1].copy()
    tex[10] = np.stack([g, g, g, np.full_like(g, 255)], -1)   # 10: a smooth opaque grey (stone/detail) texture
    npal = {7: 2}                                    # 7: a palette-animated set
    with open(os.path.join(D, 'index.tsv'), 'w') as f:
        f.write('set\tfmt\tw\th\tnbmp\tnpal\tspeed\teffect\tversion\tsetbytes\n')
        for s, im in tex.items():
            f.write('%d\t1\t%d\t%d\t1\t%d\t1\t255\t0\t0\n' % (s, im.shape[1], im.shape[0], npal.get(s, 1)))
            im.tofile(os.path.join(D, '%04d_00_00.rgba' % s))
    open(os.path.join(D, 'cart_id.txt'), 'w').write('1234abcd\n')
    pak, rep = os.path.join(T, 'n64.pak'), os.path.join(T, 'rep.tsv')
    r = subprocess.run([sys.executable, '-I', os.path.join(HD, 'build_n64_pack.py'), '--n64', D, '--out', pak, '--report', rep, '--jobs', '2'],
                       capture_output=True, text=True)
    check(r.returncode == 0, 'build_n64_pack.py runs on the fixture')
    if r.returncode == 0:
        b = open(pak, 'rb').read()
        magic, ver, count, ioff, doff, fsize, icrc, cart = struct.unpack_from('<8sIIIIIII', b)
        check(magic == b'TRKN64PK' and ver == 1 and fsize == len(b) and cart == 0x1234abcd
              and zlib.crc32(b[ioff:doff]) == icrc, 'header: magic, version, size, cart id, index CRC')
        ents = {}
        for i in range(count):
            e = struct.unpack_from('<HBBHHBBBBIIII', b, ioff + 28 * i)
            ents[e[0]] = e
            check(zlib.crc32(b[e[9]:e[9] + e[10]]) == e[11], 'entry %d data CRC' % e[0])
        want = {1: 4, 2: 3, 3: 2}
        check(all(ents.get(s, (0,) * 6)[5] == f for s, f in want.items()) and ents.get(0, (0,) * 6)[5] in (0, 5),
              'formats: grey 4-bit mask LA4, grey mask LA8, cut-out RGBA16 noise RGBA5551; opaque grey ETC1 or L8 (got %s)'
              % {s: ents[s][5] for s in want if s in ents})
        check(4 not in ents and 'not baked 4/0/0' in open(rep).read(), 'a 4-texel-wide texture is not baked (raw path) and is reported')
        why = {int(l.split('\t')[0]): l.rstrip('\n').split('\t')[-1] for l in open(rep) if l[0].isdigit()}
        check(ents.get(5, (0,) * 6)[5] == 0 and why.get(5) == 'etc1', 'ETC1 is the default: a smooth opaque colour texture is ETC1')
        check(why.get(7) == 'etc1' and ents[7][5] == 0, 'a palette-animated set is a normal ETC1 candidate (static identities)')
        check(why.get(8) == 'tiny' and ents[8][5] not in (0, 1), 'a hard-edged 16x16 texture stays lossless (tiny)')
        check(why.get(10) == 'etc1' and ents[10][5] == 0, 'a smooth opaque grey texture is ETC1 (grey is not a mask)')
        check(why.get(1) == 'mask' and why.get(2) == 'mask', 'grey with partial alpha is a mask: exact LA4/LA8')
        check(why.get(9) == 'hardedge' and ents[9][5] not in (0, 1), 'a 2-colour hard-edged texture stays lossless (hardedge)')
        check(why.get(3) == 'gate' and ents[3][5] == 2, 'colour noise fails the gate and keeps its exact format (%s)' % why)
        check(6 in ents and ents[6][6] == 1 and ents[6][3:5] == (64, 16), 'non-square 64x16: one level (short side 16)')
        for s, f in want.items():
            if s in ents:
                e = ents[s]
                name = [k for k, v in codes.items() if v == f][0]
                dec = pn.decode_level(b[e[9]:e[9] + e[3] * e[4] * pn.BPP[name]], e[3], e[4], name)
                check(np.abs(dec.astype(int) - tex[s].astype(int)).max() <= (1 if name == 'rgba5551' else 0),
                      'entry %d level 0 is the original (%s)' % (s, name))

    # ---------------------------------------------------------------- 4. the loader, compiled for real
    def pack(magic, cart, rows):
        """rows: (set, bmp, pal, fmt, w, h) -> pack bytes (one level, bytes = pattern)."""
        idx, blobs = bytearray(), []
        off = 36 + 28 * len(rows)
        for row in sorted(rows):
            s, bm, pl, f, w, h = row[:6]
            n = w * h * {0: 4, 1: 8, 5: 8}[f] // 8
            d = bytes((s * 7 + k) & 255 for k in range(n))
            crc = zlib.crc32(d) ^ (1 if len(row) > 6 else 0)          # a 7th field: a corrupt entry (read fails)
            idx += struct.pack('<HBBHHBBBBIIII', s, bm, pl, w, h, f, 1, w.bit_length() - 1, h.bit_length() - 1, off, n,
                               crc, crc)
            blobs.append(d)
            off += n
        return struct.pack('<8sIIIIIII', magic, 1, len(rows), 36, 36 + 28 * len(rows), off, zlib.crc32(bytes(idx)), cart) + bytes(idx) + b''.join(blobs)
    nsets = 4
    index = struct.pack('>I', nsets) + b''.join(struct.pack('>I', 0x100 * k) for k in range(nsets + 1))
    good = zlib.crc32(index)
    stubs = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "turok_gfx.h"
int g_cfg_hdtex, g_cfg_debug, g_tgfx_tex_evictable;
static const char *g_dir;
int turokFindDataFile(const char *name, char *out, size_t n) { snprintf(out, n, "%s/%s", g_dir, name); return access(out, R_OK) == 0; }
void plat3dsBootLog(const char *m) { (void) m; }
void CTextureLoader__InvalidateTextureCache(void) {}
void CTextureLoader__EvictDecoded(int (*pick)(const void *, int, int)) { (void) pick; }
/* stub registry: handle = slot + 1, keyed by hash */
static uint64_t s_h[64]; static int s_alive[64], s_n;
TGfxTex tgfx_tex_lookup(uint64_t h) { for (int i = 0; i < s_n; i++) if (s_h[i] == h) return (TGfxTex) (i + 1); return 0; }
int tgfx_tex_alive(TGfxTex t) { return t && s_alive[t - 1]; }
void tgfx_tex_evict(TGfxTex t) { if (t) s_alive[t - 1] = 0; }
TGfxTex tgfx_tex_create_hd(const TGfxHdImage *im, uint64_t h) { TGfxTex t = tgfx_tex_lookup(h); g_tgfx_tex_evictable = 0;
  if (t) { if (im) s_alive[t - 1] = 1; return s_alive[t - 1] ? t : 0; } if (!im) return 0;
  s_h[s_n] = h; s_alive[s_n] = 1; return (TGfxTex) ++s_n; }
'''
    main = r'''
static TGfxTex resolve(int set, int tries) {        /* ask once per "frame" while the reader works; the last answer */
  TGfxTex t = 0;
  for (int k = 0; k < tries; k++) { t = turokHdTexture((const void *) (uintptr_t) (0x10000 + 0x100 * set), 0, 0);
    turokHdFrame(); usleep(1000); }
  return t;
}
static int pack_of(TGfxTex t) {                    /* 0 = HD, 1 = baked, -1 = none */
  if (!t) return -1;
  for (int p = 0; p < PK_N; p++) for (int i = 0; i < s_pk[p].nent; i++) if (hd_hash(&s_pk[p], i) == s_h[t - 1]) return p;
  return -2; }
int main(int argc, char **argv) {
  static uint8_t idx[64]; FILE *f = fopen(argv[2], "rb"); size_t n = fread(idx, 1, sizeof idx, f); fclose(f); (void) n;
  g_dir = argv[1]; g_cfg_hdtex = atoi(argv[3]);
  turokHdInit();
  turokHdRegisterTextureSets(idx, (const void *) (uintptr_t) 0x10000);
  printf("installed hd=%d baked=%d pack_active=%d\n", turokHdInstalled(), turokN64PackInstalled(), g_turok_pack_active);
  printf("first3=%d\n", pack_of(turokHdTexture((const void *) (uintptr_t) (0x10000 + 0x100 * 3), 0, 0)));   /* one call, no frame */
  for (int s = 0; s < 4; s++) printf("set%d=%d\n", s, pack_of(resolve(s, 200)));
  if (g_cfg_hdtex) { turokHdSetEnabled(0); printf("off: set1=%d\n", pack_of(resolve(1, 200))); turokHdSetEnabled(1); printf("on: set1=%d\n", pack_of(resolve(1, 200))); }
  turokHdShutdown();
  return 0; }
'''
    for EXTRA, arm in (([], 'async'), (['-DTUROK_N64PACK_SYNC=1'], 'sync')):
        hdtex = open(os.path.join(ROOT, 'port', 'src', 'common', '08_hdtex.inc')).read()
        src = os.path.join(T, 'loader_%s.c' % arm)
        open(src, 'w').write(stubs + hdtex + main)
        exe = os.path.join(T, 'loader_' + arm)
        built = cc(src, exe, ["-I" + os.path.join(ROOT, "port", "include")] + EXTRA)
        check(built, '[%s] the real 08_hdtex.inc compiles against the stub backends' % arm)
        idxf = os.path.join(T, 'idx.bin')
        open(idxf, 'wb').write(index)

        def run(name, hdpak, n64pak, opt):
            d = os.path.join(T, arm + '_' + name)
            os.makedirs(d)
            if hdpak:
                open(os.path.join(d, 'hd_textures.pak'), 'wb').write(hdpak)
            if n64pak:
                open(os.path.join(d, 'n64_textures.pak'), 'wb').write(n64pak)
            r = subprocess.run([exe, d, idxf, str(opt)], capture_output=True, text=True, timeout=60)
            return dict(l.split('=', 1) for l in r.stdout.replace(': ', '_').split() if '=' in l) if r.returncode == 0 else {}
        if built:
            HDP = pack(b'TRKHDPK1', good, [(1, 0, 0, 0, 16, 16), (2, 0, 0, 1, 16, 16), (3, 0, 0, 0, 16, 16, 'bad')])
            N64 = pack(b'TRKN64PK', good, [(1, 0, 0, 5, 8, 8), (3, 0, 0, 0, 8, 8)])
            r = run('both_on', HDP, N64, 1)
            check(r.get('set0') == '-1' and r.get('set1') == '0' and r.get('set2') == '0' and r.get('set3') == '1',
                  '[%s] ' % arm + 'option on: HD entry > baked entry > raw (sets 1,2 HD; 3 baked: its HD read fails its CRC; 0 raw) %s' % r)
            check(r.get('first3') == ('1' if arm == 'sync' else '-1'),
                  '[%s] first use of a baked-only texture: %s' % (arm, 'the baked image at once' if arm == 'sync' else 'raw now, baked after the read'))
            check(r.get('off_set1') == '1' and r.get('on_set1') == '0', '[%s] ' % arm + 'toggle: off -> the baked image, on -> the HD image again')
            r = run('both_off', HDP, N64, 0)
            check(r.get('set1') == '1' and r.get('set2') == '-1' and r.get('set3') == '1' and r.get('set0') == '-1',
                  '[%s] ' % arm + 'option off: baked where it has an entry, raw elsewhere (HD never) %s' % r)
            r = run('wrongcart', pack(b'TRKHDPK1', good ^ 1, [(1, 0, 0, 0, 16, 16)]), pack(b'TRKN64PK', good ^ 2, [(1, 0, 0, 5, 8, 8)]), 1)
            check(r.get('baked') == '0' and all(r.get('set%d' % s) == '-1' for s in range(4)), '[%s] ' % arm + 'cart-id guard: both packs refused on another cart %s' % r)
            bad = bytearray(N64)
            bad[36 + 8] = 9                                  # an unknown fmt byte
            r = run('corrupt', None, bytes(bad), 0)
            check(r.get('baked') == '0' and r.get('set1') == '-1', '[%s] ' % arm + 'a pack with a corrupt index is refused at open %s' % r)
            r = run('hdmagic_in_n64', None, pack(b'TRKHDPK1', good, [(1, 0, 0, 0, 8, 8)]), 0)
            check(r.get('set1') == '-1', '[%s] ' % arm + 'the baked loader refuses an HD-magic file named n64_textures.pak')

print('test_n64_pack: ' + ('FAIL (%d)' % len(fails) if fails else 'PASS'))
sys.exit(1 if fails else 0)
