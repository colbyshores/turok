#!/usr/bin/env python3
"""build_n64_pack.py -- build n64_textures.pak: every cart texture pre-converted for the 3DS GPU, from the user's ROM.

The baked-original set. Same identity, reader and loader as the HD pack (port/src/common/08_hdtex.inc), its own
file and magic, built only from the ROM the build is given (never committed, never shipped unless the owner says
so). The runtime prefers an HD entry, then a baked entry, then the raw N64 decode (the never-blank fallback).

Input: the texset_dump output (tools/hd/texset_dump.c: every set's frames decoded exactly as textload.c does,
index.tsv, cart_id.txt). ETC1/ETC1A4 is the DEFAULT (the HD pack's format; owner, 2026-12-18), grey included:
  ETC1 (4 bpp)     opaque textures;
  ETC1A4 (8 bpp)   cut-out textures (alpha only 0/255: 4-bit alpha holds it exactly);
except these, which go lossless (the reason is in the report's `why` column):
  mask       grey with partial alpha: an I/IA coverage mask (smoke, glow, light, shadow): exact LA4/LA8;
  tiny       both sides <= 16 texels AND a hard high-contrast edge (pixel-exact icons and sprites);
  hardedge   <= 4 visible colours with a hard high-contrast edge (a fringe would show);
  gate       the encode fails tools/hd/etc1_gate.py (the texture magnified 4x: dE76 p99 <= 10, max <= 20, worst
             4x4-block mean <= 6.67, edge bleed <= 6.67; the owner's thresholds).
No texture in the cart's sets is dynamic: palette animation selects another (bitmap, palette) identity of static ROM
data (each its own entry here), and the only write to a palette is the once-per-load R/B version swap in
CTextureLoader__Decompress, before any decode. The dynamic textures (onscrn HUD, render targets) never use this
path.
Lossless formats:
  L8 (8)           grey and opaque: exact;
  LA4 (8)          grey, every luminance and alpha a multiple of 17: exact;
  LA8 (16)         grey with alpha: exact (the N64 CI4 IA16 palettes: I8 + A8);
  RGBA5551 (16)    the N64 RGBA16 palette/texel formats: the same bits; the GPU expands 5 bits by replication,
                   the decoder by v*255/31, a difference of at most 1/255 in a channel;
  RGBA8 (32)       anything else (none in the retail cart).
Grey textures (I/IA masks the combiner may read as coverage) are never ETC1. A texture with a side below 8 is
not baked (the raw path pads it).

Mips: Gaussian (tex3ds -m gaussian, the HD pack's filter) from the alpha-bled image, quantised per level to the
entry's format; level 0 is the original itself. Square chains end at 8x8; non-square chains end at the level whose
short side is 16 (the HD pack's rule; the PICA misreads the next ETC1 level, and it costs nothing elsewhere).

Pack format: build_hd_pack.py's (header 36 B, index 28 B/entry, data 4-byte aligned), magic "TRKN64PK", and the
index byte `fmt` extended: 0 ETC1, 1 ETC1A4, 2 RGBA5551, 3 LA8, 4 LA4, 5 L8, 6 RGBA8. n64_wlog2/hlog2 = level 0.
Deterministic: sorted keys, no timestamps.

usage: python3 -I tools/hd/build_n64_pack.py --n64 <texset_dump dir> --out n64_textures.pak
                                             [--report report.tsv] [--sheet DIR] [--jobs N] [--tex3ds tex3ds]
"""
import argparse, os, struct, subprocess, sys, tempfile, time, zlib
from concurrent.futures import ProcessPoolExecutor
import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pica_etc1                                   # noqa: E402
import pica_native as pn                           # noqa: E402
import etc1_gate                                   # noqa: E402
from build_hd_pack import HDR, ENT, bleed          # noqa: E402

MAGIC = b'TRKN64PK'
VERSION = 1
FMT = {'etc1': 0, 'etc1a4': 1, 'rgba5551': 2, 'la8': 3, 'la4': 4, 'l8': 5, 'rgba8': 6}
BITS = {'etc1': 4, 'etc1a4': 8, 'rgba5551': 16, 'la8': 16, 'la4': 8, 'l8': 8, 'rgba8': 32}
S5 = np.array([(v * 255) // 31 for v in range(32)], np.int32)
FITS5 = np.zeros(256, bool)
FITS5[S5] = True


def level_bytes(w, h, fmt):
    return w * h * BITS[fmt] // 8


def chain_dims(w, h):
    """The levels this pack stores: square to 8x8, non-square to the level whose short side is 16."""
    dims = []
    while w >= 8 and h >= 8:
        dims.append((w, h))
        if w != h and min(w, h) <= 16:
            break
        w, h = w // 2, h // 2
    return dims


def tex3ds(img, fmt, exe, mips=True):
    with tempfile.TemporaryDirectory() as td:
        src, out = os.path.join(td, 'in.png'), os.path.join(td, 'out.raw')
        Image.fromarray(img, 'RGBA').save(src)
        cmd = [exe, '-f', fmt, '-z', 'none', '-r', '-o', out, src]
        if fmt.startswith('etc1'):
            cmd[1:1] = ['-q', 'high']
        if mips:
            cmd[1:1] = ['-m', 'gaussian']
        subprocess.run(cmd, check=True, capture_output=True)
        raw = open(out, 'rb').read()
    if raw[0] != 0 or int.from_bytes(raw[1:4], 'little') != len(raw) - 4:
        raise RuntimeError('unexpected tex3ds raw header %s' % raw[:4].hex())
    return raw[4:]


def classify(img):
    r, g, b, a = (img[..., i] for i in range(4))
    grey = bool((r == g).all() and (g == b).all())
    opaque = bool((a == 255).all())
    binary_a = bool(np.isin(a, (0, 255)).all())
    if grey:
        if opaque:
            return 'l8', grey, opaque, binary_a
        if (r % 17 == 0).all() and (a % 17 == 0).all():
            return 'la4', grey, opaque, binary_a
        return 'la8', grey, opaque, binary_a
    if FITS5[r].all() and FITS5[g].all() and FITS5[b].all() and binary_a:
        return 'rgba5551', grey, opaque, binary_a
    return 'rgba8', grey, opaque, binary_a


def etc1_try(img, opaque, exe):
    """-> (chain bytes, gate scores, level-0 decode) for ETC1/ETC1A4 of this texture."""
    h, w = img.shape[:2]
    fmt = 'etc1' if opaque else 'etc1a4'
    data = tex3ds(img if opaque else bleed(img), fmt, exe)
    l0 = level_bytes(w, h, fmt)
    dec = np.frombuffer(bytes(pica_etc1.decode(data[:l0], w, h, not opaque)), np.uint8).reshape(h, w, 4).copy()
    if opaque:
        dec[..., 3] = 255
    return data, etc1_gate.score(img, dec), dec


def native_chain(img, fmt, exe):
    """Level 0 = the original, encoded exactly; levels 1.. = tex3ds's Gaussian chain (of the alpha-bled image),
    quantised to `fmt`."""
    h, w = img.shape[:2]
    dims = chain_dims(w, h)
    out = [pn.encode_level(img, fmt)]
    if len(dims) > 1:
        src = img if (img[..., 3] == 255).all() else bleed(img)
        full = tex3ds(src, 'rgba8', exe)
        off = level_bytes(w, h, 'rgba8')
        for lw, lh in dims[1:]:
            n = level_bytes(lw, lh, 'rgba8')
            lv = pn.decode_level(full[off:off + n], lw, lh, 'rgba8')
            if fmt in ('l8', 'la8', 'la4'):
                lv[..., 1] = lv[..., 0]; lv[..., 2] = lv[..., 0]      # grey stays grey (the filter is per channel)
            if fmt == 'l8':
                lv[..., 3] = 255
            out.append(pn.encode_level(lv, fmt))
            off += n
    return b''.join(out)


HARD_EDGE = 96          # luma levels between neighbouring visible texels that make a low-colour texture "hard-edged"


def exception(img, w, h, npal, grey, opaque, binary_a):
    """the lossless class of a texture, or None for ETC1/ETC1A4 (see the module doc). `npal` is not a reason: a
    palette-animated set's frames are static identities."""
    if not (opaque or binary_a):
        return 'mask' if grey else 'alpha'           # partial alpha: a coverage mask (colour: none in retail)
    vis = img[..., 3] > 0
    y = img[..., :3].astype(np.float32) @ np.array([0.299, 0.587, 0.114], np.float32)
    d = np.maximum(np.abs(np.roll(y, -1, 1) - y) * (vis & np.roll(vis, -1, 1)),
                   np.abs(np.roll(y, -1, 0) - y) * (vis & np.roll(vis, -1, 0)))
    hard = d.max() >= HARD_EDGE
    if w <= 16 and h <= 16 and hard:
        return 'tiny'
    if hard and len(np.unique(img[vis][:, :3], axis=0)) <= 4:
        return 'hardedge'
    return None


def build_entry(job):
    """-> (key, entry, data, report row) or (key, None, None, reason)."""
    key, w, h, npal, path, exe = job
    img = np.fromfile(path, np.uint8).reshape(h, w, 4)
    if w < 8 or h < 8 or (w & (w - 1)) or (h & (h - 1)):
        return key, None, None, 'side below 8 or not a power of two: raw path'
    nat, grey, opaque, binary_a = classify(img)
    fmt, scores = nat, None
    data = None
    why = exception(img, w, h, npal, grey, opaque, binary_a)
    if why is None:
        edata, scores, _ = etc1_try(img, opaque, exe)
        if etc1_gate.passes(scores):
            fmt = 'etc1' if opaque else 'etc1a4'
            why = 'etc1'
            dims = chain_dims(w, h)
            data = edata[:sum(level_bytes(lw, lh, fmt) for lw, lh in dims)]
        else:
            why = 'gate'
    if data is None:
        data = native_chain(img, fmt, exe)
    dims = chain_dims(w, h)
    if len(data) != sum(level_bytes(lw, lh, fmt) for lw, lh in dims):
        return key, None, None, 'chain size mismatch'
    # The check on what ships: level 0 decoded as the GPU samples it, against the original.
    l0 = data[:level_bytes(w, h, fmt)]
    if fmt.startswith('etc1'):
        dec = np.frombuffer(bytes(pica_etc1.decode(l0, w, h, fmt == 'etc1a4')), np.uint8).reshape(h, w, 4).copy()
        if fmt == 'etc1':
            dec[..., 3] = 255
        ok = etc1_gate.passes(etc1_gate.score(img, dec))
    else:
        dec = pn.decode_level(l0, w, h, fmt)
        d = np.abs(dec.astype(np.int32) - img.astype(np.int32))
        ok = int(d.max()) <= (1 if fmt == 'rgba5551' else 0)
    if not ok:
        return key, None, None, 'level-0 check failed (%s)' % fmt
    ent = dict(w=w, h=h, fmt=FMT[fmt], levels=len(dims), n64_wlog2=w.bit_length() - 1, n64_hlog2=h.bit_length() - 1)
    sc = scores or {}
    row = (key, fmt, w, h, len(dims), len(data), nat,
           sc.get('dE_p99', -1), sc.get('dE_max', -1), sc.get('blk_dE', -1), sc.get('blocky', -1), sc.get('edge', -1),
           etc1_gate.margin(scores) if scores else -1, why)
    return key, ent, data, row


def read_index(d):
    sets = {}
    with open(os.path.join(d, 'index.tsv')) as f:
        hdr = f.readline().rstrip('\n').split('\t')
        for line in f:
            r = dict(zip(hdr, line.rstrip('\n').split('\t')))
            sets[int(r['set'])] = (int(r['w']), int(r['h']), int(r['npal']))
    return sets


def contact_sheet(rows, n64, path, k=6):
    """Worst ETC1 that PASSED and best that FAILED, each: original | ETC1 | 4x abs diff, magnified 4x (point)."""
    cand = [r for r in rows if r[12] >= 0]
    passed = sorted([r for r in cand if r[1].startswith('etc1')], key=lambda r: -r[12])[:k]
    failed = sorted([r for r in cand if not r[1].startswith('etc1')], key=lambda r: r[12])[:k]
    tiles = []
    exe = 'tex3ds'
    for label, group in (('PASSED (worst)', passed), ('FAILED (best)', failed)):
        for r in group:
            (s, b, p), w, h = r[0], r[2], r[3]
            img = np.fromfile(os.path.join(n64, '%04d_%02d_%02d.rgba' % (s, b, p)), np.uint8).reshape(h, w, 4)
            opaque = bool((img[..., 3] == 255).all())
            _, _, dec = etc1_try(img, opaque, exe)
            diff = np.clip(np.abs(dec.astype(np.int32) - img.astype(np.int32)) * 4, 0, 255).astype(np.uint8)
            diff[..., 3] = 255
            row = np.concatenate([img, dec, diff], 1)
            big = np.asarray(Image.fromarray(row, 'RGBA').resize((row.shape[1] * 4, row.shape[0] * 4), Image.NEAREST))
            tiles.append((label, r, big))
    W = max(t[2].shape[1] for t in tiles) + 8
    H = sum(t[2].shape[0] + 20 for t in tiles)
    sheet = Image.new('RGB', (W, H), (40, 40, 40))
    from PIL import ImageDraw
    dr = ImageDraw.Draw(sheet)
    y = 0
    for label, r, big in tiles:
        dr.text((4, y + 4), '%s %04d/%02d/%02d %dx%d margin %.2f dE99 %.1f max %.1f blk %.1f edge %.1f -> %s' %
                (label, r[0][0], r[0][1], r[0][2], r[2], r[3], r[12], r[7], r[8], r[9], r[11], r[1]), fill=(255, 255, 255))
        bg = Image.new('RGB', (big.shape[1], big.shape[0]), (255, 0, 255))
        bg.paste(Image.fromarray(big, 'RGBA'), (0, 0), Image.fromarray(big, 'RGBA'))
        sheet.paste(bg, (4, y + 18))
        y += big.shape[0] + 20
    sheet.save(path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--n64', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--report', default='')
    ap.add_argument('--sheet', default='')
    ap.add_argument('--jobs', type=int, default=os.cpu_count())
    ap.add_argument('--tex3ds', default='tex3ds')
    a = ap.parse_args()
    t0 = time.time()
    sets = read_index(a.n64)
    jobs = []
    for fn in sorted(os.listdir(a.n64)):
        if not fn.endswith('.rgba'):
            continue
        s, b, p = (int(x) for x in fn[:-5].split('_'))
        w, h, npal = sets[s]
        jobs.append(((s, b, p), w, h, npal, os.path.join(a.n64, fn), a.tex3ds))
    with ProcessPoolExecutor(a.jobs) as ex:
        res = list(ex.map(build_entry, jobs, chunksize=4))
    res.sort(key=lambda x: x[0])
    ok = [(k, e, d, row) for k, e, d, row in res if e]
    bad = [(k, why) for k, e, d, why in res if not e]
    index = bytearray()
    data_off = HDR.size + ENT.size * len(ok)
    off = data_off
    blobs = []
    for k, e, d, _ in ok:
        pad = (-off) & 3
        off += pad
        blobs.append(b'\0' * pad + d)
        # crc256 = crc of the tail from the first level whose larger side is <= 256 (the loader's Old 3DS tier)
        w, h, skip, lv = e['w'], e['h'], 0, 0
        fname = [n for n, v in FMT.items() if v == e['fmt']][0]
        while max(w, h) > 256 and lv < e['levels'] - 1:
            skip += level_bytes(w, h, fname)
            w, h, lv = w // 2, h // 2, lv + 1
        index += ENT.pack(k[0], k[1], k[2], e['w'], e['h'], e['fmt'], e['levels'], e['n64_wlog2'], e['n64_hlog2'],
                          off, len(d), zlib.crc32(d), zlib.crc32(d[skip:]))
        off += len(d)
    cart = int(open(os.path.join(a.n64, 'cart_id.txt')).read().strip(), 16)
    hdr = HDR.pack(MAGIC, VERSION, len(ok), HDR.size, data_off, off, zlib.crc32(bytes(index)), cart)
    tmp = a.out + '.tmp'
    with open(tmp, 'wb') as f:
        f.write(hdr)
        f.write(index)
        for b in blobs:
            f.write(b)
    os.replace(tmp, a.out)
    rows = [row for _, _, _, row in ok]
    if a.report:
        with open(a.report, 'w') as f:
            f.write('# build_n64_pack.py report; thresholds %s\n' % etc1_gate.THRESHOLDS)
            f.write('set\tbmp\tpal\tfmt\tw\th\tlevels\tbytes\tnative\tdE_p99\tdE_max\tblk_dE\tblocky\tedge\tmargin\twhy\n')
            for r in rows:
                f.write('%d\t%d\t%d\t%s\t%d\t%d\t%d\t%d\t%s\t%.2f\t%.2f\t%.2f\t%.2f\t%.2f\t%.3f\t%s\n' % (r[0] + r[1:]))
            for k, why in bad:
                f.write('# not baked %d/%d/%d: %s\n' % (k + (why,)))
    if a.sheet:
        contact_sheet(rows, a.n64, a.sheet)
    split = {}
    for r in rows:
        c = split.setdefault(r[1], [0, 0, 0])
        c[0] += 1; c[1] += r[5]; c[2] += r[2] * r[3]
    rgba8_bytes = sum(r[2] * r[3] * 4 for r in rows)
    print('build_n64_pack: %d entries, %d not baked; %s = %.2f MB (all levels; the same texels as RGBA8 without mips: '
          '%.2f MB); %.0f s' % (len(ok), len(bad), a.out, off / 1048576.0, rgba8_bytes / 1048576.0, time.time() - t0))
    for f in sorted(split, key=lambda x: BITS[x]):
        c = split[f]
        print('build_n64_pack:   %-8s %5d textures %8.1f KB (%d texels at level 0, %.2f B/texel incl. mips)'
              % (f, c[0], c[1] / 1024.0, c[2], c[1] / float(c[2])))
    whys = {}
    for r in rows:
        whys[r[13]] = whys.get(r[13], 0) + 1
    print('build_n64_pack:   why: %s; overall %.2f B/texel incl. mips' % (
        ', '.join('%s %d' % kv for kv in sorted(whys.items())), sum(r[5] for r in rows) / float(sum(r[2] * r[3] for r in rows))))


if __name__ == '__main__':
    main()
