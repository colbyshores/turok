#!/usr/bin/env python3
"""test_hd_pack.py — gate for the HD texture tools (tools/hd/), on a synthetic fixture (no iDDQD archive).

1. Decoders: tools/hd/pica_etc1.py and port/include/tgfx_etc1.h (compiled here) reproduce tex3ds's own
   preview decode of an ETC1 and an ETC1A4 encode, exactly (colour where alpha > 0, and alpha).
2. Mapping (hd_map.py): a fake cart of 14 sets and a fake pack named the remaster's way — rows stored
   bottom-up, indices drifting by +2 after set 3, two cart sets moved to the pack's tail, one upscale
   repainted far from its original — must come back as the right (set, bitmap, palette) keys with the
   right proofs, the mirror-expanded file marked `crop`, and the repeated file left out.
3. Pack (build_hd_pack.py): header and index CRCs, sorted keys, ETC1 for opaque / ETC1A4 for cut-out
   originals, the non-square ETC1 chain stopped at its 16-texel side, crc256 over the 256 tail, and level 0
   decoded back to the N64 size matching the original (orientation, crop).
4. Silhouette (build_hd_pack.py step 7): a cut-out upscaled faithfully is packed; the same subject redrawn with
   another framing (a mid-frond tile become a whole frond with its tip: retail set 1028, whose fern drew as a
   bowl, run-data/hdtex_wrong_image_2026-12-19) is left out, whatever its colour PSNR.
Needs tex3ds (devkitPro tools/bin), gcc, numpy, Pillow. Prints PASS or FAIL lines; exit 1 on failure.
"""
import io, os, struct, subprocess, sys, tempfile, zlib
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HD = os.path.join(ROOT, 'tools', 'hd')
sys.path.insert(0, HD)
import pica_etc1  # noqa: E402

fails = []


def check(cond, what):
    print(('PASS  ' if cond else 'FAIL  ') + what)
    if not cond:
        fails.append(what)


def pattern(w, h, seed, alpha=None):
    """A smooth, distinctive RGBA image (survives a 4x upscale and an ETC1 round trip)."""
    rng = np.random.RandomState(seed)
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    img = np.zeros((h, w, 4), np.float32)
    for c in range(3):
        fx, fy, ph = rng.uniform(0.5, 3.0), rng.uniform(0.5, 3.0), rng.uniform(0, 6.28)
        img[..., c] = 128 + 100 * np.sin(2 * np.pi * (fx * x / w + fy * y / h) + ph)
    img[..., 3] = 255
    if alpha == 'cutout':
        img[..., 3] = np.where((x // 4 + y // 4) % 3 == 0, 0, 255)
    return np.clip(img, 0, 255).astype(np.uint8)


def test_decoders(td):
    img = pattern(32, 16, 1)
    img[..., 3] = np.where(np.arange(32)[None, :] % 5 == 0, 0, np.where(np.arange(16)[:, None] % 3 == 0, 119, 255))
    src = os.path.join(td, 'dec.png')
    Image.fromarray(img, 'RGBA').save(src)
    ctest = os.path.join(td, 'etc1test')
    with open(ctest + '.c', 'w') as f:
        f.write('#include <stdio.h>\n#include <stdlib.h>\n#include "tgfx_etc1.h"\n'
                'int main(int c, char **v) { static uint8_t in[1 << 16]; static uint32_t out[1 << 14];\n'
                ' FILE *f = fopen(v[1], "rb"); size_t n = fread(in, 1, sizeof in, f); fclose(f);\n'
                ' tgfx_etc1_decode(in + 4, out, (uint32_t) atoi(v[2]), (uint32_t) atoi(v[3]), atoi(v[4]));\n'
                ' fwrite(out, 4, (size_t) atoi(v[2]) * atoi(v[3]), stdout); return n < 4; }\n')
    subprocess.run(['gcc', '-O1', '-I', os.path.join(ROOT, 'port', 'include'), ctest + '.c', '-o', ctest], check=True)
    for fmt, alpha in (('etc1', 0), ('etc1a4', 1)):
        raw, prev = os.path.join(td, fmt + '.raw'), os.path.join(td, fmt + '_prev.png')
        subprocess.run(['tex3ds', '-f', fmt, '-q', 'high', '-z', 'none', '-r', '-o', raw, '-p', prev, src],
                       check=True, capture_output=True)
        data = open(raw, 'rb').read()
        ref = np.asarray(Image.open(prev).convert('RGBA')).astype(int)
        py = np.frombuffer(bytes(pica_etc1.decode(data[4:], 32, 16, alpha)), np.uint8).reshape(16, 32, 4).astype(int)
        c = np.frombuffer(subprocess.run([ctest, raw, '32', '16', str(alpha)], check=True, capture_output=True).stdout,
                          np.uint8).reshape(16, 32, 4).astype(int)
        vis = ref[..., 3] > 0
        for name, got in (('pica_etc1.py', py), ('tgfx_etc1.h', c)):
            ok = (np.abs(got[..., :3] - ref[..., :3])[vis].max() == 0) and (np.abs(got[..., 3] - ref[..., 3]).max() == 0)
            check(ok, '%s decodes tex3ds %s exactly' % (name, fmt.upper()))


def make_fixture(td):
    """Fake cart (texset_dump layout) + fake remaster-named pack."""
    n64, hd = os.path.join(td, 'n64'), os.path.join(td, 'hd', 'textures')
    os.makedirs(n64)
    os.makedirs(hd)
    sets = []                                   # (set, fmt, w, h, nbmp, alpha)
    for s in range(14):
        w, h = (16, 32) if s == 7 else (32, 32) if s % 2 else (32, 16)
        sets.append((s, 1, w, h, 2 if s == 9 else 1, 'cutout' if s == 5 else None))
    with open(os.path.join(n64, 'cart_id.txt'), 'w') as f:
        f.write('5eed5eed\n')
    with open(os.path.join(n64, 'index.tsv'), 'w') as f:
        f.write('set\tfmt\tw\th\tnbmp\tnpal\tspeed\teffect\tversion\tsetbytes\n')
        for s, fmt, w, h, nb, alpha in sets:
            f.write('%d\t%d\t%d\t%d\t%d\t1\t1\t255\t0\t0\n' % (s, fmt, w, h, nb))
            for b in range(nb):
                img = pattern(w, h, 100 + s * 7 + b, alpha)
                if s == 11:                     # the tile the cart draws with mirror wrap
                    img = pattern(w, h, 999)
                img.tofile(os.path.join(n64, '%04d_%02d_00.rgba' % (s, b)))
    # Remaster numbering: sets 0-3 keep their index, then +2 (cart 4 and 5 moved to the tail, HD 12, 13).
    hd_of = {s: s for s in range(4)}
    hd_of.update({s: s - 2 for s in range(6, 14)})
    hd_of.update({4: 12, 5: 13})
    for s, fmt, w, h, nb, alpha in sets:
        for b in range(nb):
            img = np.fromfile(os.path.join(n64, '%04d_%02d_00.rgba' % (s, b)), np.uint8).reshape(h, w, 4)
            big = np.asarray(Image.fromarray(img, 'RGBA').resize((w * 4, h * 4), Image.BICUBIC)).copy()
            if s == 8:                          # repainted: far from the original, carried by its neighbours
                rng = np.random.RandomState(5)
                big[..., :3] = np.clip(big[..., :3].astype(int) // 2 + rng.randint(0, 128, big[..., :3].shape), 0, 255)
            if s == 11:                         # the remaster's 2x2 mirror expansion of the tile
                q = np.asarray(Image.fromarray(img, 'RGBA').resize((w * 2, h * 2), Image.BICUBIC))
                top = np.concatenate([q, q[:, ::-1]], 1)
                big = np.concatenate([top, top[::-1]], 0)
            if s == 12:                         # a 2x2 repeat: would draw at twice the frequency
                q = np.asarray(Image.fromarray(img, 'RGBA').resize((w * 2, h * 2), Image.BICUBIC))
                big = np.tile(q, (2, 2, 1))
            Image.fromarray(big[::-1].copy(), 'RGBA').save(os.path.join(hd, 'tex%04d_%02d.png' % (hd_of[s], b)))
    return n64, os.path.join(td, 'hd'), hd_of


def read_tsv(path):
    rows, hdr = [], None
    for line in open(path):
        if line.startswith('#'):
            continue
        v = line.rstrip('\n').split('\t')
        if hdr is None:
            hdr = v
        else:
            rows.append(dict(zip(hdr, v)))
    return rows


def test_map_and_pack(td):
    n64, hdsrc, hd_of = make_fixture(td)
    full, mp = os.path.join(td, 'full.tsv'), os.path.join(td, 'map.tsv')
    subprocess.run([sys.executable, '-I', os.path.join(HD, 'hd_map.py'), '--n64', n64, '--hd', hdsrc, '--out', full,
                    '--map', mp, '--jobs', '2'], check=True, capture_output=True)
    rows = {r['name']: r for r in read_tsv(full)}
    wrong = []
    for s, h in hd_of.items():
        r = rows.get('tex%04d_00.png' % h)
        if s == 12:
            continue
        if not r or r['key'] != '%d/0/0' % s or not r['verdict'].startswith('CONFIRMED'):
            wrong.append((s, h, r and r['key'], r and r['verdict']))
    check(not wrong, 'hd_map recovers every drifted, moved and flipped set (%s)' % (wrong or 'all keys right'))
    check(rows['tex%04d_00.png' % hd_of[8]]['verdict'] == 'CONFIRMED_BRACKETED',
          'a repaint far from its original is carried by its exact neighbours (BRACKETED)')
    check(rows['tex%04d_00.png' % hd_of[12]]['verdict'] == 'LAYOUT_REPEAT', 'a 2x2-repeat layout is left out')
    check(rows['tex%04d_01.png' % hd_of[9]]['key'] == '9/1/0', 'animation frame MM maps to bitmap MM')
    m = {(int(r['set']), int(r['bmp']), int(r['pal'])): r for r in read_tsv(mp)}
    check(m.get((11, 0, 0), {}).get('fix') == 'crop', 'a mirror-expanded file is marked crop')
    check((12, 0, 0) not in m and (5, 0, 0) in m and m[(5, 0, 0)]['alpha'] == 'cutout', 'map rows and alpha classes')

    pak = os.path.join(td, 'hd.pak')
    subprocess.run([sys.executable, '-I', os.path.join(HD, 'build_hd_pack.py'), '--hd', hdsrc, '--map', mp, '--n64', n64,
                    "--out", pak, "--jobs", "2"], check=True, capture_output=True)
    data = open(pak, 'rb').read()
    magic, ver, count, ioff, doff, size, icrc, cart = struct.unpack_from('<8sIIIIIII', data, 0)
    check(magic == b'TRKHDPK1' and ver == 1 and ioff == 36 and doff == 36 + 28 * count and size == len(data)
          and cart == 0x5eed5eed, 'pack header (magic, version, offsets, size, cart fingerprint)')
    check(zlib.crc32(data[ioff:doff]) == icrc, 'pack index CRC')
    ents = [struct.unpack_from('<HBBHHBBBBIIII', data, ioff + 28 * i) for i in range(count)]
    keys = [(e[0], e[1], e[2]) for e in ents]
    check(keys == sorted(keys) and len(keys) == len(m), 'entries sorted by key, one per map row')
    ok_crc = ok_fmt = ok_pix = True
    for (s, b, p, w, h, fmt, levels, wl2, hl2, off, sz, crc, crc256) in ents:
        chain = data[off:off + sz]
        ok_crc &= zlib.crc32(chain) == crc
        skip, lw, lh, lv = 0, w, h, 0
        while max(lw, lh) > 256 and lv < levels - 1:
            skip += pica_etc1.level_bytes(lw, lh, fmt)
            lw, lh, lv = lw // 2, lh // 2, lv + 1
        ok_crc &= zlib.crc32(chain[skip:]) == crc256
        ok_fmt &= fmt == (1 if m[(s, b, p)]['alpha'] != 'opaque' else 0)
        exp = sum(pica_etc1.level_bytes(w >> i, h >> i, fmt) for i in range(levels))
        ok_fmt &= exp == sz
        if s == 7:
            check(fmt == 0 and min(w >> (levels - 1), h >> (levels - 1)) == 16,
                  'non-square ETC1 chain stops at its 16-texel side (%dx%d, %d levels)' % (w, h, levels))
        dec = np.frombuffer(bytes(pica_etc1.decode(chain[:pica_etc1.level_bytes(w, h, fmt)], w, h, fmt)),
                            np.uint8).reshape(h, w, 4)
        nw, nh = 1 << wl2, 1 << hl2
        small = np.asarray(Image.fromarray(dec, 'RGBA').resize((nw, nh), Image.BOX)).astype(np.float32)
        orig = np.fromfile(os.path.join(n64, '%04d_%02d_00.rgba' % (s, b)), np.uint8).reshape(nh, nw, 4).astype(np.float32)
        vis = orig[..., 3] > 0
        err = np.abs(small[..., :3] - orig[..., :3])[vis].mean()
        if s != 8:                              # the repaint is meant to differ
            ok_pix &= err < 12
            if err >= 12:
                print('      set %d level 0 vs N64: mean error %.1f' % (s, err))
    check(ok_crc, 'every entry crc and crc256 match its bytes')
    check(ok_fmt, 'ETC1 for opaque originals, ETC1A4 otherwise; chain sizes match the PICA layout')
    check(ok_pix, 'level 0 decodes back onto the N64 original (orientation, crop, channels)')


def frond(w, h, taper):
    """A cut-out palm-frond tile: a rachis down the middle, leaflets slanting to the edges; `taper` narrows it to a
    tip at the bottom (the remaster's whole-frond framing) instead of running edge to edge (the cart's tile)."""
    y, x = np.mgrid[0:h, 0:w].astype(np.float32) + 0.5
    dx = np.abs(x - w / 2.0)
    leaf = ((y * 8.0 / h - dx * 8.0 / w) % 2.0) < 1.0
    reach = (w / 2.0) * (1.0 - y / h) if taper else w / 2.0
    a = ((dx < w / 32.0 + 0.5) | (leaf & (dx < reach))).astype(np.uint8) * 255
    img = np.zeros((h, w, 4), np.uint8)
    img[..., 0], img[..., 1], img[..., 2], img[..., 3] = 60, 120 + (y * 2).astype(np.uint8) % 60, 40, a
    return img


def test_silhouette(td):
    import shutil
    sys.path.insert(0, HD)
    import build_hd_pack as bp
    tex3ds = shutil.which('tex3ds') or os.path.join(os.environ.get('DEVKITPRO', '/opt/devkitpro'), 'tools/bin/tex3ds')
    ver = subprocess.run([tex3ds, '--version'], capture_output=True).stdout
    n64 = frond(32, 32, False)
    arms = (('faithful 4x upscale', frond(128, 128, False), True),
            ('redrawn as a whole frond with its tip', frond(128, 128, True), False))
    for what, big, keep in arms:
        buf = io.BytesIO()
        Image.fromarray(big[::-1].copy(), 'RGBA').save(buf, format='PNG')   # the archive stores rows bottom-up
        r = dict(set=1028, bmp=0, pal=0, fix=set(), n64_w=32, n64_h=32, alpha='cutout', psnr=0.0)
        key, ent, data, why = bp.build_entry((r, buf.getvalue(), n64, tex3ds, 512, '', ver))
        f = getattr(bp, 'silhouette_agreement', None)
        agree = f(np.asarray(Image.fromarray(big, 'RGBA')), n64) if f else float('nan')
        check(bool(ent) == keep, 'silhouette gate: a cut-out %s is %s (agreement %.2f; %s)'
              % (what, 'packed' if keep else 'left out', agree, why))


def main():
    with tempfile.TemporaryDirectory() as td:
        test_decoders(td)
        test_map_and_pack(td)
        test_silhouette(td)
    print('test_hd_pack: %s' % ('PASS' if not fails else 'FAIL (%d)' % len(fails)))
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
