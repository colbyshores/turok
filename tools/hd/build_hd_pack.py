#!/usr/bin/env python3
"""build_hd_pack.py — build hd_textures.pak (ETC1/ETC1A4 + Gaussian mip chains) from the iDDQD archive.

Input: the archive (iddqd.zip, iddqd.kpf or an extracted dir; third-party, never in the repo), the committed
mapping tools/hd/hd_map.tsv (Stage 1 proof), and the decoded N64 originals (texset_dump output) for the
composite fix and the build-time check. Output: one pack file, format below. Deterministic: same inputs and
tool versions, same bytes (entries sorted by key, no timestamps).

Per entry (the Forsaken pipeline, forsaken/tools/texture/regen_hd_textures_4k.sh, with this port's
orientation and alpha rules):
  1. the HD PNG, flipped to top-down: the archive stores rows bottom-up, and both this port's upload
     (c3d_tile_rgba8) and tex3ds put image row 0 at texture memory row 0 = the N64 image's top row;
  2. fixes from the map: crop (mirror-expanded art -> top-left quadrant), over_n64 (opaque original:
     composite over the N64 texel), luma (achromatic original: store luma);
  3. resized (Lanczos) to the N64 texture's aspect at a power-of-two scale, top level <= 512 (TOP_MAX);
     opaque originals drop the HD alpha, others bleed colour into alpha-0 texels so the mips do not pull
     cut-out edges toward black (MDK lesson);
  4. `tex3ds -f etc1|etc1a4 -q high -m gaussian -z none -r` — Forsaken's encoder, quality and mip filter;
  5. non-square ETC1 chains stop at the level whose short side is 16: PICA misreads the next level on
     hardware (vault 30-architecture/patterns/pica200-nonsquare-etc1-mip-misread-cap-at-16.md);
  6. checked: level 0 decoded (pica_etc1.py), area-downscaled to the N64 size and compared with the N64
     original; it must stay within 2 dB of the mapping's own PSNR, capped at the 30 dB near-exact line
     (catches orientation, crop and channel mistakes that a visual spot check would miss);
  7. cut-out entries keep the cart texture's silhouette: the alpha-tested pixels ARE the object's outline, so an
     HD cut-out is a replacement only if it covers the same shape. The agreement is the soft IoU of two coverage
     maps at the HD level-0 size: the HD texels passing the runtime's alpha test, and the N64 original's opaque
     texels magnified to that size; each averaged over cells of 1/8 of the short side, so a leaf edge moved by a
     texel still agrees and a different framing does not. Both runtimes' cut-out rules are measured (PC TEX_EDGE
     alpha > 0.19, 3DS foliage alpha > 0xC0) and the lower must reach SILHOUETTE_MIN. The iDDQD remaster redrew many foliage tiles for its own models (a mid-frond tile
     became a whole frond with its tip, a leaf a branch); step 6 cannot see it, because its floor is relative to
     the mapping's own PSNR (10 dB for a frond). On the cart's geometry such an image fills texels the original
     left empty and empties texels it filled: set 1028's fern drew as a bowl
     (run-data/hdtex_wrong_image_2026-12-19). A texture left out draws its N64 original, which is always right.

Pack format (little-endian, both hosts are little-endian):
  header  36 B: char magic[8] "TRKHDPK1"; u32 version (1); u32 count; u32 index_off (36);
                u32 data_off; u32 file_size; u32 index_crc (CRC-32 of the index bytes);
                u32 cart_crc (CRC-32 of the cart's texture-set index, texset_dump cart_id.txt: the keys are
                that cart's set numbers, so the runtime refuses the pack on any other cart)
  index   count x 28 B, sorted by (set, bmp, pal):
                u16 set; u8 bmp; u8 pal; u16 w; u16 h (level 0, power of two);
                u8 fmt (0 ETC1, 1 ETC1A4); u8 levels; u8 n64_wlog2; u8 n64_hlog2;
                u32 data_off (absolute); u32 data_size (all levels); u32 crc (CRC-32 of the data);
                u32 crc256 (CRC-32 of the tail from the first level whose larger side is <= 256)
  data    per entry, the PICA mip chain exactly as C3D_TexInitMipmap lays it out: level 0 first, each level
          8x8-tiled ETC1 (w*h/2 B) or ETC1A4 (w*h B), contiguous. Starting at level K is reading the tail
          from data_off + sum(size of levels < K): the Old 3DS 256 tier skips the 512 level without reading
          it. Entries are 4-byte aligned.

usage: python3 -I tools/hd/build_hd_pack.py --hd <iddqd.zip> --map tools/hd/hd_map.tsv --n64 <texset_dump dir>
                                            --out hd_textures.pak [--jobs N] [--top 512] [--tex3ds tex3ds]
                                            [--cache DIR | env TUROK_HD_CACHE]
"""
import argparse, hashlib, io, os, struct, subprocess, sys, tempfile, time, zlib
from concurrent.futures import ProcessPoolExecutor
import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pica_etc1                                   # noqa: E402
from hd_map import open_hd_source                  # noqa: E402

MAGIC = b'TRKHDPK1'
VERSION = 1
HDR = struct.Struct('<8sIIIIIII')
ENT = struct.Struct('<HBBHHBBBBIIII')
TOP_MAX = 512
PSNR_SLACK = 2.0
EXACT_DB = 30.0                                   # hd_map.py's near-exact line
SILHOUETTE_MIN = 0.74                             # step 7: in the retail census's widest gap near it (0.727 | 0.753),
                                                  # run-data/hdtex_wrong_image_2026-12-19
CUTOUT_REFS = (0.19, 0xC0 / 255.0)                # PC TEX_EDGE (gl/01_state.inc), 3DS foliage alpha test (c3d)


def silhouette_agreement(hd, n64):
    """Step 7: soft IoU of the coverage maps at the HD size (hd: decoded level 0; n64: the original, magnified
    nearest), the lower of the two runtimes' cut-out rules."""
    h, w = hd.shape[:2]
    nh, nw = n64.shape[:2]
    q = max(1, min(w, h) // 8)
    orig = np.kron((n64[..., 3] > 0).astype(np.float32), np.ones((h // nh, w // nw), np.float32))
    soft = lambda m: m.reshape(h // q, q, w // q, q).mean(axis=(1, 3))
    worst = 1.0
    for ref in CUTOUT_REFS:
        a, b = soft((hd[..., 3].astype(np.float32) / 255.0 > ref).astype(np.float32)), soft(orig)
        den = float(np.maximum(a, b).sum())
        worst = min(worst, float(np.minimum(a, b).sum()) / den if den > 0 else 1.0)
    return worst


def read_map(path):
    rows = []
    with open(path) as f:
        hdr = None
        for line in f:
            if line.startswith('#'):
                continue
            v = line.rstrip('\n').split('\t')
            if hdr is None:
                hdr = v
                continue
            r = dict(zip(hdr, v))
            for k in ('set', 'bmp', 'pal', 'n64_w', 'n64_h', 'hd_w', 'hd_h'):
                r[k] = int(r[k])
            r['psnr'] = float(r['psnr'])
            r['fix'] = set() if r['fix'] == '-' else set(r['fix'].split(','))
            rows.append(r)
    return rows


def n64_image(d, r):
    return np.fromfile(os.path.join(d, '%04d_%02d_%02d.rgba' % (r['set'], r['bmp'], r['pal'])),
                       np.uint8).reshape(r['n64_h'], r['n64_w'], 4)


def pot_floor(v):
    p = 1
    while p * 2 <= v:
        p *= 2
    return p


def target_size(r, src_w, src_h, top):
    """N64 aspect, power-of-two scale, no bigger than the source detail or `top`; 0 = no upscale left."""
    s = min(pot_floor(max(1, src_w // r['n64_w'])), pot_floor(max(1, src_h // r['n64_h'])),
            pot_floor(top // max(r['n64_w'], r['n64_h'])))
    if s < 2:
        return 0, 0
    w, h = r['n64_w'] * s, r['n64_h'] * s
    while min(w, h) < 8:          # PICA's smallest level is 8 texels on a side
        w, h = w * 2, h * 2
    return w, h


def bleed(rgba):
    """Fill alpha-0 texels' colour from visible neighbours (8 dilation passes, then the visible mean),
    so filtered mips and bilinear taps do not pull cut-out edges toward black."""
    a = rgba[..., 3] > 0
    if a.all() or not a.any():
        return rgba
    col = rgba[..., :3].astype(np.float32) * a[..., None]
    w = a.astype(np.float32)
    have = a.copy()
    for _ in range(8):
        acc = np.zeros_like(col)
        cnt = np.zeros_like(w)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                acc += np.roll(np.roll(col, dy, 0), dx, 1)
                cnt += np.roll(np.roll(w, dy, 0), dx, 1)
        grow = (~have) & (cnt > 0)
        col[grow] = acc[grow] / cnt[grow][:, None]
        w[grow] = 1.0
        have |= grow
    col[~have] = rgba[..., :3][a].mean(axis=0)
    out = rgba.copy()
    out[..., :3] = np.clip(col + 0.5, 0, 255).astype(np.uint8)
    out[..., 3][~a] = 0
    return out


def premul_psnr(a, b):
    fa = a.astype(np.float32)
    fb = b.astype(np.float32)
    fa[..., :3] *= fa[..., 3:4] / 255.0
    fb[..., :3] *= fb[..., 3:4] / 255.0
    mse = float(((fa - fb) ** 2).mean())
    return 99.0 if mse < 1e-9 else 10 * np.log10(255.0 ** 2 / mse)


def prepare(r, png, n64, top):
    """Steps 1-3: the image tex3ds encodes. -> (rgba array, alpha) or (None, reason)."""
    hd = Image.open(io.BytesIO(png)).convert('RGBA').transpose(Image.FLIP_TOP_BOTTOM)
    if 'crop' in r['fix']:
        hd = hd.crop((0, 0, hd.size[0] // 2, hd.size[1] // 2))
    tw, th = target_size(r, hd.size[0], hd.size[1], top)
    if not tw:
        return None, 'no upscale left after the fixes'
    img = np.asarray(hd.resize((tw, th), Image.LANCZOS)).copy()
    alpha = r['alpha'] != 'opaque'
    if 'over_n64' in r['fix']:
        bg = np.asarray(Image.fromarray(n64, 'RGBA').resize((tw, th), Image.BILINEAR)).astype(np.float32)
        fa = img[..., 3:4].astype(np.float32) / 255.0
        img[..., :3] = np.clip(img[..., :3] * fa + bg[..., :3] * (1 - fa) + 0.5, 0, 255).astype(np.uint8)
    if 'luma' in r['fix']:
        img[..., :3] = luma(img)[..., None]
    if alpha:
        img = bleed(img)
    else:
        img[..., 3] = 255
    return img, alpha


def luma(img):
    y = img[..., :3].astype(np.float32) @ np.array([0.299, 0.587, 0.114], np.float32)
    return np.clip(y + 0.5, 0, 255).astype(np.uint8)


def encode(img, alpha, tex3ds, cache, ver):
    """Step 4, cached by its exact input: tex3ds -q high takes 10-70 s per 512 texture."""
    buf = io.BytesIO()
    Image.fromarray(img, 'RGBA').save(buf, format='PNG')
    png = buf.getvalue()
    fmt = 'etc1a4' if alpha else 'etc1'
    path = None
    if cache:
        path = os.path.join(cache, hashlib.sha256(ver + fmt.encode() + png).hexdigest() + '.raw')
        if os.path.exists(path):
            return open(path, 'rb').read()
    with tempfile.TemporaryDirectory() as td:
        src, out = os.path.join(td, 'in.png'), os.path.join(td, 'out.raw')
        open(src, 'wb').write(png)
        subprocess.run([tex3ds, '-f', fmt, '-q', 'high', '-m', 'gaussian', '-z', 'none', '-r', '-o', out, src],
                       check=True, capture_output=True)
        raw = open(out, 'rb').read()
    if path:
        tmp = path + '.%d' % os.getpid()
        open(tmp, 'wb').write(raw)
        os.replace(tmp, path)
    return raw


def build_entry(job):
    """-> (key, entry fields, chain bytes, log line) or (key, None, None, reason)."""
    r, png, n64, tex3ds, top, cache, ver = job
    key = (r['set'], r['bmp'], r['pal'])
    img, alpha = prepare(r, png, n64, top)
    if img is None:
        return key, None, None, alpha
    th, tw = img.shape[:2]
    raw = encode(img, alpha, tex3ds, cache, ver)
    # -z none still writes the 4-byte compression header: type 0, 24-bit little-endian size.
    if raw[0] != 0 or int.from_bytes(raw[1:4], 'little') != len(raw) - 4:
        return key, None, None, 'unexpected tex3ds raw header %s' % raw[:4].hex()
    data = raw[4:]
    levels, w, h, sizes = 0, tw, th, []
    while w >= 8 and h >= 8:
        sizes.append(pica_etc1.level_bytes(w, h, alpha))
        levels += 1
        if not alpha and w != h and min(w, h) == 16:
            break                                   # non-square ETC1: stop at the 16-texel short side
        w, h = w // 2, h // 2
    full = 0
    w, h = tw, th
    while w >= 8 and h >= 8:
        full += pica_etc1.level_bytes(w, h, alpha)
        w, h = w // 2, h // 2
    if len(data) != full:
        return key, None, None, 'tex3ds wrote %d bytes, chain needs %d' % (len(data), full)
    data = data[:sum(sizes)]
    # Step 6: level 0 back to the N64 size against the original. A wrong orientation, crop or channel order
    # costs well over PSNR_SLACK; ETC1 itself costs a near-exact copy a few dB, so the floor is capped at the
    # mapping's own near-exact line.
    dec = np.frombuffer(bytes(pica_etc1.decode(data[:sizes[0]], tw, th, alpha)), np.uint8).reshape(th, tw, 4)
    small = np.asarray(Image.fromarray(dec, 'RGBA').resize((r['n64_w'], r['n64_h']), Image.BOX)).copy()
    ref = n64.copy()
    if 'luma' in r['fix']:
        ref[..., :3] = luma(ref)[..., None]
    if not alpha:
        ref[..., 3] = 255
        small[..., 3] = 255
    got = premul_psnr(small, ref)
    if got < min(r['psnr'], EXACT_DB) - PSNR_SLACK:
        return key, None, None, 'check failed: %.1f dB vs map %.1f dB' % (got, r['psnr'])
    if r['alpha'] == 'cutout':
        sil = silhouette_agreement(dec, n64)
        if sil < SILHOUETTE_MIN:
            return key, None, None, 'silhouette: coverage agreement %.2f < %.2f (another drawing of it)' % (
                sil, SILHOUETTE_MIN)
    ent = dict(w=tw, h=th, fmt=1 if alpha else 0, levels=levels,
               n64_wlog2=r['n64_w'].bit_length() - 1, n64_hlog2=r['n64_h'].bit_length() - 1)
    return key, ent, data, '%dx%d %s L%d %.1fdB' % (tw, th, 'A4' if alpha else 'E1', levels, got)


def tail_bytes(e, data, cap):
    """Bytes a loader reads when it starts at the first level whose larger side is <= cap
    (port/src/common/08_hdtex.inc hd_skip: never past the last level)."""
    w, h, off, lv = e['w'], e['h'], 0, 0
    while max(w, h) > cap and lv < e['levels'] - 1:
        off += pica_etc1.level_bytes(w, h, e['fmt'] == 1)
        w, h, lv = w // 2, h // 2, lv + 1
    return len(data) - off


def tier_bytes(ents, cap):
    return sum(tail_bytes(e, d, cap) for e, d in ents)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--hd', required=True)
    ap.add_argument('--map', required=True)
    ap.add_argument('--n64', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--jobs', type=int, default=os.cpu_count())
    ap.add_argument('--top', type=int, default=TOP_MAX)
    ap.add_argument('--tex3ds', default='tex3ds')
    ap.add_argument('--cache', default=os.environ.get('TUROK_HD_CACHE', ''),
                    help='directory of tex3ds outputs keyed by their exact input (see encode())')
    a = ap.parse_args()
    if a.cache:
        os.makedirs(a.cache, exist_ok=True)
    ver = subprocess.run([a.tex3ds, '--version'], capture_output=True).stdout
    t0 = time.time()
    rows = read_map(a.map)
    want = {r['hd'] for r in rows}
    pngs = {n: b for n, b in open_hd_source(a.hd) if n in want}
    missing = sorted(want - set(pngs))
    if missing:
        sys.exit('build_hd_pack: %d mapped files missing from %s (first: %s)' % (len(missing), a.hd, missing[0]))
    jobs = [(r, pngs[r['hd']], n64_image(a.n64, r), a.tex3ds, a.top, a.cache, ver) for r in rows]
    with ProcessPoolExecutor(a.jobs) as ex:
        res = list(ex.map(build_entry, jobs, chunksize=2))
    res.sort(key=lambda x: x[0])
    ok = [(k, e, d) for k, e, d, _ in res if e]
    bad = [(k, why) for k, e, d, why in res if not e]
    for k, why in bad:
        print('build_hd_pack: skip %d/%d/%d: %s' % (k + (why,)), file=sys.stderr)
    index = bytearray()
    data_off = HDR.size + ENT.size * len(ok)
    off = data_off
    blobs = []
    for k, e, d in ok:
        pad = (-off) & 3
        off += pad
        blobs.append(b'\0' * pad + d)
        skip = len(d) - tail_bytes(e, d, 256)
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
    ents = [(e, d) for _, e, d in ok]
    fmts = sum(1 for e, _ in ents if e['fmt'] == 1)
    print('build_hd_pack: %d entries (%d ETC1, %d ETC1A4), %d skipped; %s = %.2f MB; reads: 512 tier %.2f MB, '
          '256 tier %.2f MB; %.0f s' % (len(ok), len(ok) - fmts, fmts, len(bad), a.out, off / 1048576.0,
                                         tier_bytes(ents, 512) / 1048576.0, tier_bytes(ents, 256) / 1048576.0,
                                         time.time() - t0))


if __name__ == '__main__':
    main()
